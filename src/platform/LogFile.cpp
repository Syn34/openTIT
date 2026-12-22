// openTIT - The log file (see LogFile.h).
#include "platform/LogFile.h"

#include "platform/BuildInfo.h"
#include "platform/UserFiles.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <deque>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>

#if defined(_WIN32)
#include <fcntl.h>
#include <io.h>
#endif

namespace plat {

namespace {

const char* const kLogFile = "opentit.log";
const char* const kPreviousLogFile = "opentit.previous.log";

constexpr size_t kMaxFileBytes = 4u << 20;        // informative messages and warnings
constexpr size_t kMaxErrorBytes = 5u << 20;       // errors
constexpr uint32_t kMaxSameText = 3;              // of one message
constexpr uint32_t kMaxSameKindInfo = 6000;       // of messages with one format
constexpr uint32_t kMaxSameKind = 1000;
constexpr size_t kMaxRemembered = 20000;          // different messages told apart
constexpr size_t kKeptLines = 60;                 // held in memory once the file is full

struct LogFile {
    std::timed_mutex lock;
    std::FILE* file = nullptr;
    std::string name;
    size_t bytes = 0;
    bool lineStart = true;   // the next text begins a line, which starts with the time (seconds)
    bool full = false;
    std::unordered_map<std::string, uint32_t> texts;   // how often a message came
    std::unordered_map<std::string, uint32_t> kinds;   // how many came with one format
    std::deque<std::string> kept;
    uint32_t heldBack = 0;
    std::timed_mutex contextLock;
    std::map<std::string, std::string> context;
};

LogFile& TheLogFile()
{
    static LogFile* const s_log = new LogFile;   // used until the very end of the process
    return *s_log;
}

using TimedLock = std::unique_lock<std::timed_mutex>;
// A thread that crashed may hold a lock for good.
constexpr std::chrono::milliseconds kCrashPatience{ 500 };

std::string TimeStamp()
{
    char text[32];
    std::snprintf(text, sizeof(text), "%8.3f ", double(GetSystemTimeUsec()) / 1e6);
    return text;
}

const char* Prefix(LogLevel level)
{
    return level == LogLevel::Warning ? "[warn] " : level == LogLevel::Error ? "[error] " : "";
}

// The functions below need the lock.

void Put(LogFile& log, const std::string& text)
{
    if (text.empty())
        return;
    const std::string whole = (log.lineStart ? TimeStamp() : std::string()) + text;
    std::fwrite(whole.data(), 1, whole.size(), log.file);
    std::fflush(log.file);
    log.bytes += whole.size();
    log.lineStart = whole.back() == '\n';
}

void PutLine(LogFile& log, const std::string& line)
{
    if (!log.lineStart)
        std::fputc('\n', log.file);
    log.lineStart = true;
    Put(log, line + "\n");
}

void PutKept(LogFile& log)
{
    if (log.kept.empty())
        return;
    PutLine(log, "== The last messages:");
    for (const std::string& line : log.kept)
        std::fputs(line.c_str(), log.file);
    log.kept.clear();
    std::fflush(log.file);
}

// Counts a message; says whether it is written, and what is added to it.
bool Admit(LogFile& log, LogLevel level, const char* format, const std::string& text, std::string& addition)
{
    if (log.texts.size() < kMaxRemembered || log.texts.count(text)) {
        const uint32_t count = ++log.texts[text];
        if (count > kMaxSameText) {
            // The tenth, hundredth, ... of the same message is written with its number.
            uint32_t power = 10;
            while (power < count)
                power *= 10;
            if (power != count)
                return false;
            addition = " (" + std::to_string(count) + " times so far)";
        }
    }
    // A bare "%s" says nothing about the kind: the start of the text does.
    std::string kind = format;
    if (kind.size() < 6)
        kind.append(text, 0, 24);
    const uint32_t limit = level == LogLevel::Info ? kMaxSameKindInfo : kMaxSameKind;
    const uint32_t count = ++log.kinds[kind];
    if (count == limit)
        addition += " (further messages of this kind are left out)";
    return count <= limit;
}

#if defined(_WIN32)
// A window program has no console: what is printed, by the libraries mostly, goes to the log
// line by line.
void CapturePrintedText()
{
    int ends[2];
    if (_pipe(ends, 1 << 16, _O_BINARY | _O_NOINHERIT) != 0)
        return;
    for (std::FILE* stream : { stdout, stderr }) {
        if (_fileno(stream) < 0 && !std::freopen("NUL", "w", stream))
            continue;
        std::fflush(stream);
        _dup2(ends[1], _fileno(stream));
        std::setvbuf(stream, nullptr, _IONBF, 0);
    }
    _close(ends[1]);
    std::thread([from = ends[0]] {
        std::string line;
        char buffer[1024];
        for (int got; (got = _read(from, buffer, sizeof(buffer))) > 0;) {
            for (int i = 0; i < got; ++i) {
                if (buffer[i] != '\r')
                    line += buffer[i];
                if (buffer[i] == '\n' || line.size() > 2000) {
                    if (line != "\n")
                        WriteLogFile(LogLevel::Info, "", line.c_str());
                    line.clear();
                }
            }
        }
    }).detach();
}
#endif

} // namespace

void StartLogFile()
{
    LogFile& log = TheLogFile();
    {
        TimedLock lock(log.lock);
        if (log.file)
            return;
        log.name = GetUserFolder() + kLogFile;
        std::error_code ec;
        std::filesystem::rename(HostPath(log.name), HostPath(GetUserFolder() + kPreviousLogFile), ec);
        log.file = OpenHostFile(log.name, "wb");
        if (!log.file)
            return;
        const std::time_t now = std::time(nullptr);
        char date[64] = "";
        std::strftime(date, sizeof(date), "%Y-%m-%d %H:%M:%S", std::localtime(&now));
        std::fprintf(log.file, "openTIT %s, built %s, started %s\n", GetBuildCommit(), GetBuildDate(), date);
        std::fflush(log.file);
    }
#if defined(_WIN32)
    CapturePrintedText();
#endif
}

void WriteLogFile(LogLevel level, const char* format, const char* text)
{
    LogFile& log = TheLogFile();
    TimedLock lock(log.lock);
    if (!log.file || !*text)
        return;
    std::string whole = text;
    std::string addition;
    if (!Admit(log, level, format, whole, addition)) {
        ++log.heldBack;
        return;
    }
    if (!addition.empty())
        whole.insert(whole.back() == '\n' ? whole.size() - 1 : whole.size(), addition);
    whole.insert(0, Prefix(level));
    if (level != LogLevel::Info && whole.back() != '\n')
        whole += '\n';
    if (log.bytes < (level == LogLevel::Error ? kMaxErrorBytes : kMaxFileBytes)) {
        Put(log, whole);
        return;
    }
    if (!log.full) {
        log.full = true;
        PutLine(log, "== The log is full. The last messages follow when the program ends.");
    }
    log.kept.push_back(TimeStamp() + whole);
    if (log.kept.size() > kKeptLines)
        log.kept.pop_front();
}

void FinishLogFile()
{
    LogFile& log = TheLogFile();
    TimedLock lock(log.lock);
    if (!log.file)
        return;
    PutKept(log);
    if (log.heldBack != 0)
        PutLine(log, "== " + std::to_string(log.heldBack) + " repeated messages were left out");
    log.heldBack = 0;
}

void WriteCrashText(const char* text)
{
    LogFile& log = TheLogFile();
    TimedLock lock(log.lock, kCrashPatience);
    if (!log.file)
        return;
    PutKept(log);
    std::string_view rest = text;
    while (!rest.empty()) {
        const size_t end = rest.find('\n');
        PutLine(log, std::string(rest.substr(0, end)));
        rest.remove_prefix(end == std::string_view::npos ? rest.size() : end + 1);
    }
    TimedLock contextLock(log.contextLock, kCrashPatience);
    for (const auto& [what, value] : log.context)
        PutLine(log, "  " + what + ": " + value);
}

const std::string& GetLogFileName() { return TheLogFile().name; }

void SetLogContext(const char* what, const std::string& value)
{
    LogFile& log = TheLogFile();
    TimedLock lock(log.contextLock);
    log.context[what] = value;
}

} // namespace plat

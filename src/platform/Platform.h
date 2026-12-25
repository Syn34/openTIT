// openTIT - Sly Cooper: Thieves in Time, PC reimplementation.
//
// Platform abstraction layer.
//
// The PS3 build talks to the LV2 kernel and Sony system libraries
// (sys_lwmutex, sys_ppu_thread, cellSysutil, cellFs, ...). Game and engine
// code in this project never calls an OS API directly; it goes through the
// small interface below, which has a portable implementation in
// Platform.cpp built on the C++ standard library.
#pragma once

#include <atomic>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace plat {

// ---------------------------------------------------------------------------
// Logging (replaces the TTY output the PS3 build sent through sys_tty_write)
// ---------------------------------------------------------------------------
enum class LogLevel { Info, Warning, Error };
void Log(LogLevel level, const char* fmt, ...);
void LogV(LogLevel level, const char* fmt, va_list args);

// ---------------------------------------------------------------------------
// Time
// ---------------------------------------------------------------------------
// Microseconds since an arbitrary fixed point (sys_time_get_system_time).
uint64_t GetSystemTimeUsec();
// High resolution tick counter (the PPU time base register) and its rate.
uint64_t GetTimeBase();
uint64_t GetTimeBaseFrequency();
void SleepUsec(uint64_t usec);
// Waits for a counter of running jobs to reach zero (the console polled it every 300 us).
void WaitForZero(const std::atomic<uint32_t>& counter);

// Puts the calling thread ahead of the game's own threads (the console gave
// its sound threads high priorities), so that loading a level cannot starve
// the sound output. Nothing changes where the system refuses.
void RaiseThreadPriority();

// ---------------------------------------------------------------------------
// Synchronisation
// ---------------------------------------------------------------------------
// The engine uses lightweight recursive mutexes everywhere (sys_lwmutex with
// SYS_SYNC_RECURSIVE). std::recursive_mutex has the same semantics.
using Mutex = std::recursive_mutex;
using ScopedLock = std::lock_guard<std::recursive_mutex>;

// ---------------------------------------------------------------------------
// System events (cellSysutil replacement)
// ---------------------------------------------------------------------------
// Event codes match the console values so the game-side handlers can keep
// their original meaning.
enum SystemEvent : uint32_t {
    kSystemEvent_RequestExitGame = 0x0101,
    kSystemEvent_DrawingBegin    = 0x0121,
    kSystemEvent_DrawingEnd      = 0x0122,
    kSystemEvent_SystemMenuOpen  = 0x0131,
    kSystemEvent_SystemMenuClose = 0x0132,
};

using SystemEventCallback = void (*)(uint32_t event, uint32_t param, void* userdata);

// Four callback slots exist on the console; we keep the same limit.
constexpr int kNumSystemCallbackSlots = 4;
bool RegisterSystemCallback(int slot, SystemEventCallback callback, void* userdata);
bool UnregisterSystemCallback(int slot);
// Dispatches queued system events to the registered callbacks.
void DispatchSystemCallbacks();
// Queue an event (used by the windowing backend, e.g. when the window closes).
void PostSystemEvent(uint32_t event, uint32_t param = 0);

// ---------------------------------------------------------------------------
// System message dialog (cellMsgDialog replacement)
// ---------------------------------------------------------------------------
enum class DialogButtons { None, Ok, YesNo };
struct MessageDialogStyle {
    DialogButtons buttons = DialogButtons::Ok;
    bool defaultNo = false;       // the cursor starts on "no"
    bool canCancel = true;        // the cancel button closes the dialog
    bool showBackground = true;   // the game is dimmed behind the dialog
};
// Answers handed to the dialog callback.
enum DialogResult : int { kDialog_Other = 0, kDialog_Yes = 1, kDialog_No = 2 };
using MessageDialogCallback = void (*)(int result, void* userdata);
// Opens a dialog with `text` (or the system text of `errorCode`); the
// callback runs from DispatchSystemCallbacks once it is answered. False
// when a dialog is already open. On PC a dialog with buttons is a message box
// over the game window: the call waits for the answer when it comes from the
// window's thread, otherwise that thread asks at its next dispatch. Without a
// window the answer is the style's default ("ok", "no" where the cursor starts
// on it). A dialog without buttons is a notice and only logged.
bool OpenMessageDialog(const char* text, const MessageDialogStyle& style, MessageDialogCallback callback,
                       void* userdata);
bool OpenErrorDialog(uint32_t errorCode, MessageDialogCallback callback, void* userdata);
// Closes the open dialog (as answered) / takes it down without an answer.
void CloseMessageDialog();
void AbortMessageDialog();

// ---------------------------------------------------------------------------
// Process
// ---------------------------------------------------------------------------
[[noreturn]] void ExitProcess(int code);

// Physical memory of the machine in bytes (sys_memory_get_user_memory_size
// on the console); zero where the host does not tell.
struct MemoryInfo {
    uint64_t total = 0;
    uint64_t available = 0;
};
MemoryInfo GetMemoryInfo();

// ---------------------------------------------------------------------------
// Files
// ---------------------------------------------------------------------------
// Root directory that holds the extracted game data (the contents of
// PS3_GAME/USRDIR), with a trailing slash. Defaults to the current working
// directory, can be overridden with the OPENTIT_DATA environment variable
// (which may also name the disc's or PS3_GAME's folder).
const std::string& GetDataRoot();
// Chooses the folder (PS3_GAME/USRDIR) before the file system starts; see sly/GameSetup.
void SetDataRoot(const std::string& folder);
// `path` with '/' separators and, when it lies below the data root, relative to it.
std::string StripDataRoot(std::string path);
// Translate a game path ("System\\Shaders.Zip", "/dev_hdd0/...") to a host path. Where
// the host tells upper from lower case, existing files are found whatever the case.
std::string ToHostPath(const char* gamePath);
// Where a file the game writes goes: below the user folder (platform/UserFiles.h), never
// among the game's own files. ToHostPath() finds it there again.
std::string ToWritablePath(const char* gamePath);
// `folder` (with its slash) + `relative`, spelled in the case the host has it.
std::string FindHostPath(const std::string& folder, const std::string& relative);

// What a path of the host's file system (UTF-8) leads to. A file or folder inside a mounted disc
// image (platform/DiscImage.h) counts like any other.
struct HostEntry {
    std::string name;       // without the path
    bool isDirectory = false;
    bool readOnly = false;
    uint64_t size = 0;      // files only
    int64_t modified = 0;   // seconds since 1970, 0 when unknown
};
bool GetHostEntry(const std::string& hostPath, HostEntry& entry);
bool HostPathExists(const std::string& hostPath);
// The contents of a folder in the order of their names; false when it cannot be opened.
bool ListHostFolder(const std::string& hostPath, std::vector<HostEntry>& entries);

class File {
public:
    enum class Mode { Read, Write, Append };
    static std::unique_ptr<File> Open(const char* gamePath, Mode mode);
    // The same for a path of the host's file system (UTF-8).
    static std::unique_ptr<File> OpenHost(const std::string& hostPath, Mode mode);
    virtual ~File() = default;
    virtual size_t Read(void* dst, size_t bytes) = 0;
    virtual size_t Write(const void* src, size_t bytes) = 0;
    virtual bool Seek(int64_t offset, int whence) = 0;
    virtual int64_t Tell() const = 0;
    virtual int64_t Size() const = 0;
};
bool FileExists(const char* gamePath);

} // namespace plat

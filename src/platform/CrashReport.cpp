// openTIT - Crash and standstill reports (see CrashReport.h).
#include "platform/CrashReport.h"

#include "platform/LogFile.h"
#include "platform/Platform.h"
#include "platform/UserFiles.h"

#include <atomic>
#include <chrono>
#include <climits>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <stdexcept>
#include <string>
#include <thread>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#if !defined(NOMINMAX)
#define NOMINMAX
#endif
#include <windows.h>
#include <tlhelp32.h>
#elif defined(__linux__)
#include <cstring>
#include <dlfcn.h>
#include <execinfo.h>
#include <pthread.h>
#include <unistd.h>
#endif

// The sanitizers bring their own reports.
#if defined(__SANITIZE_ADDRESS__)
#define OPENTIT_HAS_SANITIZER 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define OPENTIT_HAS_SANITIZER 1
#endif
#endif

namespace plat {

namespace {

constexpr int kMaxFrames = 48;
constexpr uint64_t kStandstillUsec = 20u * 1000 * 1000;
constexpr int kMaxStandstillReports = 5;

// Return addresses of a thread, innermost call first.
struct CallStack {
    void* frames[kMaxFrames];
    int count = 0;
};

const char* const g_mainThreadName = "main";
thread_local const char* t_threadName = nullptr;
std::atomic<uint64_t> g_lastBeat{ 0 };
std::atomic<int> g_watchPauses{ 0 };

std::string Format(const char* format, ...)
{
    char text[512];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    return text;
}

// The type and text of the exception a terminating thread carries.
std::string DescribeCurrentException()
{
    const std::exception_ptr current = std::current_exception();
    if (!current)
        return "std::terminate without an exception";
    try {
        std::rethrow_exception(current);
    } catch (const std::exception& e) {
        return std::string("uncaught C++ exception: ") + e.what();
    } catch (...) {
        return "uncaught C++ exception of an unknown type";
    }
}

std::atomic<bool> g_reported{ false };

#if defined(_WIN32)

using ContextRecord = CONTEXT;
HANDLE g_mainThread = nullptr;

void WalkStack(ContextRecord context, CallStack& stack)
{
    stack.count = 0;
#if defined(_M_X64) || defined(__x86_64__)
    while (stack.count < kMaxFrames && (context.Rip || stack.count == 0)) {
        const DWORD64 stackBefore = context.Rsp;
        stack.frames[stack.count++] = reinterpret_cast<void*>(context.Rip);
        DWORD64 imageBase = 0;
        if (PRUNTIME_FUNCTION function = RtlLookupFunctionEntry(context.Rip, &imageBase, nullptr)) {
            void* handlerData = nullptr;
            DWORD64 frame = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, imageBase, context.Rip, function, &context, &handlerData, &frame,
                             nullptr);
        } else {
            // No unwind data: a call through a bad pointer (the return address is on top of the
            // stack) or a small helper that has pushed a few registers. The first address of
            // known code is where it goes back to.
            constexpr int kSearched = 8;
            DWORD64 top[kSearched] = {};
            SIZE_T got = 0;
            ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(context.Rsp), top, sizeof(top), &got);
            int slot = 0;
            while (slot < kSearched && !(top[slot] && RtlLookupFunctionEntry(top[slot], &imageBase, nullptr)))
                ++slot;
            if (slot == kSearched)
                break;
            context.Rip = top[slot];
            context.Rsp += 8 * DWORD64(slot + 1);
        }
        if (context.Rsp <= stackBefore)
            break;
        // Anything outside the loaded modules is not a call any more.
        HMODULE module = nullptr;
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                reinterpret_cast<const wchar_t*>(context.Rip), &module))
            break;
    }
#else
    (void)context;
#endif
}

std::string DescribeAddress(const void* address)
{
    HMODULE module = nullptr;
    if (!address || !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            static_cast<const wchar_t*>(address), &module))
        return Format("%p (in no module)", address);
    wchar_t path[MAX_PATH] = L"";
    GetModuleFileNameW(module, path, MAX_PATH);
    const wchar_t* name = path;
    for (const wchar_t* p = path; *p; ++p)
        if (*p == L'\\' || *p == L'/')
            name = p + 1;
    // The program goes by one name whatever its file was renamed to.
    const uintptr_t offset = reinterpret_cast<uintptr_t>(address) - reinterpret_cast<uintptr_t>(module);
    if (module == GetModuleHandleW(nullptr))
        return Format("sly4.exe+0x%llX", static_cast<unsigned long long>(offset));
    return Format("%ls+0x%llX", name, static_cast<unsigned long long>(offset));
}

#elif defined(__linux__)

pthread_t g_mainThread;
CallStack g_mainStack;                  // written by the main thread for the watch
std::atomic<bool> g_mainStackReady{ false };

std::string DescribeAddress(const void* address)
{
    Dl_info info{};
    if (!dladdr(address, &info) || !info.dli_fname)
        return Format("%p (in no module)", address);
    const char* name = std::strrchr(info.dli_fname, '/');
    name = name ? name + 1 : info.dli_fname;
    return Format("%s+0x%llX%s%s", name, static_cast<unsigned long long>(
                                             static_cast<const char*>(address) - static_cast<char*>(info.dli_fbase)),
                  info.dli_sname ? " " : "", info.dli_sname ? info.dli_sname : "");
}

#endif

#if defined(_WIN32) || defined(__linux__)

std::string DescribeStack(const CallStack& stack, int first = 0)
{
    std::string text;
    for (int i = first; i < stack.count; ++i)
        text += (i == first ? "  at " : "  from ") + DescribeAddress(stack.frames[i]) + "\n";
    return text;
}

// Writes a crash once; a second one, of another thread or in here, is left alone.
bool WriteCrash(const std::string& what, const CallStack& stack, int first = 0)
{
    if (g_reported.exchange(true))
        return false;
    WriteCrashText(("CRASH in the " + std::string(t_threadName ? t_threadName : "unnamed") + " thread: " + what + "\n" +
                    DescribeStack(stack, first)).c_str());
    return true;
}

#endif

#if defined(_WIN32)

const char* ExceptionName(DWORD code)
{
    switch (code) {
    case EXCEPTION_ACCESS_VIOLATION: return "access violation";
    case EXCEPTION_STACK_OVERFLOW: return "stack overflow";
    case EXCEPTION_INT_DIVIDE_BY_ZERO: return "integer division by zero";
    case EXCEPTION_INT_OVERFLOW: return "integer overflow in a division";
    case EXCEPTION_ILLEGAL_INSTRUCTION: return "illegal instruction";
    case EXCEPTION_IN_PAGE_ERROR: return "a file or page could not be read";
    case EXCEPTION_BREAKPOINT: return "breakpoint";
    default: return "exception";
    }
}

std::string DescribeRegisters(const ContextRecord& c)
{
#if defined(_M_X64) || defined(__x86_64__)
    const struct { const char* name; DWORD64 value; } kRegisters[] = {
        { "rax", c.Rax }, { "rbx", c.Rbx }, { "rcx", c.Rcx }, { "rdx", c.Rdx }, { "rsi", c.Rsi }, { "rdi", c.Rdi },
        { "rbp", c.Rbp }, { "rsp", c.Rsp }, { "r8", c.R8 },   { "r9", c.R9 },   { "r10", c.R10 }, { "r11", c.R11 },
        { "r12", c.R12 }, { "r13", c.R13 }, { "r14", c.R14 }, { "r15", c.R15 },
    };
    std::string text = "\n ";
    for (const auto& r : kRegisters)
        text += Format(" %s=%llX", r.name, static_cast<unsigned long long>(r.value));
    return text;
#else
    (void)c;
    return std::string();
#endif
}

void ShowCrashBox()
{
    std::wstring log;
    const std::string& name = GetLogFileName();
    log.resize(size_t(MultiByteToWideChar(CP_UTF8, 0, name.data(), int(name.size()), nullptr, 0)));
    MultiByteToWideChar(CP_UTF8, 0, name.data(), int(name.size()), log.data(), int(log.size()));
    const std::wstring text = L"The game stopped because of an error. What happened is written in\n\n" + log;
    MessageBoxW(nullptr, text.c_str(), L"Sly Cooper: Thieves in Time", MB_OK | MB_ICONERROR | MB_SETFOREGROUND | MB_TASKMODAL);
}

void ReportExceptionHere(EXCEPTION_POINTERS* info)
{
    const EXCEPTION_RECORD& record = *info->ExceptionRecord;
    std::string what = Format("%s (%08lX)", ExceptionName(record.ExceptionCode), record.ExceptionCode);
    if (record.ExceptionCode == EXCEPTION_ACCESS_VIOLATION && record.NumberParameters >= 2) {
        const ULONG_PTR kind = record.ExceptionInformation[0];
        what += Format(" %s address %llX", kind == 0 ? "reading" : kind == 1 ? "writing" : "executing",
                       static_cast<unsigned long long>(record.ExceptionInformation[1]));
    }
    what += DescribeRegisters(*info->ContextRecord);
    CallStack stack;
    WalkStack(*info->ContextRecord, stack);
    if (WriteCrash(what, stack))
        ShowCrashBox();
    else
        Sleep(60000);   // another thread is reporting; it ends the process
}

struct CrashedThread {
    EXCEPTION_POINTERS* info;
    const char* name;
};

DWORD WINAPI ReportThread(void* argument)
{
    const auto* crashed = static_cast<const CrashedThread*>(argument);
    t_threadName = crashed->name;
    ReportExceptionHere(crashed->info);
    return 0;
}

// The report is written by a thread of its own: the one that crashed may have no stack left.
LONG WINAPI ReportException(EXCEPTION_POINTERS* info)
{
    CrashedThread crashed{ info, t_threadName };
    if (const HANDLE thread = CreateThread(nullptr, 0, ReportThread, &crashed, 0, nullptr))
        WaitForSingleObject(thread, INFINITE);
    else
        ReportExceptionHere(info);
    TerminateProcess(GetCurrentProcess(), 3);
    return EXCEPTION_EXECUTE_HANDLER;
}

[[noreturn]] void ReportStop(const std::string& what)
{
    CONTEXT context;
    RtlCaptureContext(&context);
    CallStack stack;
    WalkStack(context, stack);
    if (WriteCrash(what, stack))
        ShowCrashBox();
    TerminateProcess(GetCurrentProcess(), 3);
    std::_Exit(3);
}

void OnTerminate() { ReportStop(DescribeCurrentException()); }
void OnAbort(int) { ReportStop("the program ended itself (abort)"); }
void OnPureCall() { ReportStop("pure virtual function call"); }

void InstallHandlers()
{
    SetUnhandledExceptionFilter(ReportException);
    ULONG reserve = 64 * 1024;   // to report a stack overflow on
    SetThreadStackGuarantee(&reserve);
    std::set_terminate(OnTerminate);
    std::signal(SIGABRT, OnAbort);
    _set_purecall_handler(OnPureCall);
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_mainThread, 0, FALSE,
                    DUPLICATE_SAME_ACCESS);
}

// Only what cannot need a lock of the stopped thread happens while it is stopped.
void CaptureMainThread(CallStack& stack)
{
    CONTEXT context = {};
    context.ContextFlags = CONTEXT_FULL;
    if (!g_mainThread || SuspendThread(g_mainThread) == DWORD(-1))
        return;
    if (GetThreadContext(g_mainThread, &context))
        WalkStack(context, stack);
    ResumeThread(g_mainThread);
}

#elif defined(__linux__)

[[noreturn]] void EndByDefault(int signal)
{
    std::signal(signal, SIG_DFL);
    raise(signal);
    std::_Exit(3);
}

void OnFatalSignal(int signal, siginfo_t* info, void*)
{
    CallStack stack;
    stack.count = backtrace(stack.frames, kMaxFrames);
    WriteCrash(Format("signal %d (%s), address %p", signal, strsignal(signal), info ? info->si_addr : nullptr), stack, 2);
    EndByDefault(signal);
}

void OnTerminate()
{
    CallStack stack;
    stack.count = backtrace(stack.frames, kMaxFrames);
    WriteCrash(DescribeCurrentException(), stack, 1);
    EndByDefault(SIGABRT);
}

void OnStackRequest(int)
{
    g_mainStack.count = backtrace(g_mainStack.frames, kMaxFrames);
    g_mainStackReady = true;
}

void InstallHandlers()
{
    CallStack warmUp;
    warmUp.count = backtrace(warmUp.frames, kMaxFrames);   // loads what it needs
    static char s_signalStack[128 * 1024];
    stack_t alternate{};
    alternate.ss_sp = s_signalStack;
    alternate.ss_size = sizeof(s_signalStack);
    sigaltstack(&alternate, nullptr);
    struct sigaction action {};
    action.sa_sigaction = OnFatalSignal;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK;
    for (int signal : { SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT })
        sigaction(signal, &action, nullptr);
    struct sigaction request {};
    request.sa_handler = OnStackRequest;
    request.sa_flags = SA_RESTART;
    sigaction(SIGUSR2, &request, nullptr);
    std::set_terminate(OnTerminate);
    g_mainThread = pthread_self();
}

void CaptureMainThread(CallStack& stack)
{
    g_mainStackReady = false;
    if (pthread_kill(g_mainThread, SIGUSR2) != 0)
        return;
    for (int i = 0; i < 100 && !g_mainStackReady; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    if (g_mainStackReady)
        stack = g_mainStack;
}

#endif

#if defined(_WIN32) || defined(__linux__)

void WatchMainThread()
{
    NameThread("watch");
    uint64_t reportedBeat = 0;
    for (int reports = 0; reports < kMaxStandstillReports;) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        // After a crash the main thread stands still behind its message box.
        if (g_reported)
            return;
        const uint64_t beat = g_lastBeat;
        if (g_watchPauses != 0 || beat == reportedBeat || GetSystemTimeUsec() - beat < kStandstillUsec)
            continue;
        reportedBeat = beat;
        ++reports;
        CallStack stack;
        CaptureMainThread(stack);
        WriteCrashText(("STANDSTILL: the main thread has not moved for " + std::to_string(kStandstillUsec / 1000000) +
                        " seconds. It is\n" + DescribeStack(stack)).c_str());
    }
}

#endif

} // namespace

#if (defined(_WIN32) || defined(__linux__)) && !defined(OPENTIT_HAS_SANITIZER)
void InstallCrashReport()
{
    NameThread(g_mainThreadName);
    InstallHandlers();
}

void Heartbeat()
{
    if (!t_threadName || t_threadName != g_mainThreadName)
        return;
    if (g_lastBeat.exchange(GetSystemTimeUsec()) == 0)
        std::thread(WatchMainThread).detach();
}
#else
void InstallCrashReport() { NameThread("main"); }
void Heartbeat() {}
#endif

void NameThread(const char* name)
{
    t_threadName = name;
}

namespace {

int Recurse(volatile int depth)
{
    volatile char block[1024];
    block[0] = char(depth);
    return depth == INT_MAX ? 0 : Recurse(depth + 1) + block[0];
}

} // namespace

void FailOnRequest()
{
    const std::string fault = GetEnvironment("OPENTIT_FAULT");
    volatile int zero = 0;
    if (fault == "read")
        zero = *static_cast<volatile int*>(reinterpret_cast<void*>(uintptr_t(zero) + 0x18));
    else if (fault == "call")
        reinterpret_cast<void (*)()>(uintptr_t(zero))();
    else if (fault == "stack")
        zero = Recurse(0);
    else if (fault == "throw")
        throw std::runtime_error("asked for by OPENTIT_FAULT");
    else if (fault == "abort")
        std::abort();
    else if (fault == "divide")
        zero = 100 / zero;
    else if (fault == "thread")
        std::thread([] { *static_cast<volatile int*>(reinterpret_cast<void*>(uintptr_t(8))) = 1; }).join();
    else if (fault == "hang")
        std::this_thread::sleep_for(std::chrono::seconds(28));
}

WatchPause::WatchPause() { ++g_watchPauses; }
WatchPause::~WatchPause()
{
    if (g_lastBeat != 0)
        g_lastBeat = GetSystemTimeUsec();
    --g_watchPauses;
}

} // namespace plat

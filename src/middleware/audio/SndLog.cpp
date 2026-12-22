// Sony SCREAM / MultiStream diagnostics: formatted error output, error-cause reporting and
// the default (unset) external memory hooks from src/common/loader.cpp.
#include "middleware/audio/SndLog.h"

#include "middleware/audio/SndBank.h"
#include "middleware/audio/SndRound8.h"

#include <cstdarg>
#include <cstdio>

#include "platform/Platform.h"

namespace snd {

namespace {
bool g_silent = false;                          // suppresses all library output
ErrorOutputFunc g_errorOutput = nullptr;        // receives formatted error text
ErrorCauseHandler g_errorCauseHandler = nullptr;  // receives raw error causes
char g_errorBuffer[512];
}  // namespace

void SetSilent(bool silent) { g_silent = silent; }
void SetErrorOutput(ErrorOutputFunc func) { g_errorOutput = func; }
void SetErrorCauseHandler(ErrorCauseHandler handler) { g_errorCauseHandler = handler; }

// @func 0x006E45F8 sndErrorPrintf
void ErrorPrintf(const char* fmt, ...) {
    if (g_silent)
        return;
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(g_errorBuffer, sizeof(g_errorBuffer), fmt, args);
    va_end(args);
    if (g_errorOutput)
        g_errorOutput(g_errorBuffer);
    else
        plat::Log(plat::LogLevel::Error, "%s", g_errorBuffer);
}

void InfoPrintf(const char* fmt, ...) {
    if (g_silent)
        return;
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(g_errorBuffer, sizeof(g_errorBuffer), fmt, args);
    va_end(args);
    if (g_errorOutput)
        g_errorOutput(g_errorBuffer);
    else
        plat::Log(plat::LogLevel::Info, "%s", g_errorBuffer);
}

namespace r8 { extern bool g_traceGrains; }
char g_traceBuffer[512];  // 0x011D71C0

// @func 0x006E46BC GrainTracePrintf
void GrainTracePrintf(const char* fmt, ...) {
    if (!r8::g_traceGrains) return;
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(g_traceBuffer, sizeof(g_traceBuffer), fmt, args);
    va_end(args);
    if (g_errorOutput)
        g_errorOutput(g_traceBuffer);
    else
        plat::Log(plat::LogLevel::Info, "%s", g_traceBuffer);
}

// @func 0x006E45D4 sndDebugPrintf
void DebugPrintf(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    std::vprintf(fmt, args);
    va_end(args);
}

// @func 0x006E4780 sndReportErrorCause
void ReportErrorCause(int32_t cause, uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    if (g_errorCauseHandler) {
        g_errorCauseHandler(cause, a, b, c, d);
        return;
    }
    if (!g_silent)
        ErrorPrintf("SCREAM Error: cause %d -> %u, %u, %u, %u\n", cause, a, b, c, d);
}

// NOTE: reached only through a dispatch table; reports cause 0x5F (unsupported request)
// with the request's first byte and fails.
// @func 0x006E1824 sndUnsupportedRequest
int32_t UnsupportedRequest(void* /*context*/, void* /*unused*/, const uint8_t* request) {
    ReportErrorCause(0x5F, request[0], 0, 0, 0);
    return -1;
}

// @func 0x006E34E0 sndDefaultExternalAlloc
void* DefaultExternalAlloc(uint32_t /*size*/) {
    ErrorPrintf("%s(%d) : External memory functions are required for this platform.\n", "src/common/loader.cpp", 83);
    return nullptr;
}

// @func 0x006E351C sndDefaultExternalFree
void DefaultExternalFree(void* /*block*/) {
    ErrorPrintf("%s(%d) : External memory functions are required for this platform.\n", "src/common/loader.cpp", 101);
}

ExternalAllocFunc g_externalAlloc = nullptr;  // 0x00F8E328
ExternalFreeFunc g_externalFree = nullptr;    // 0x00F8E32C
SoundBank* g_bankList = nullptr;              // 0x00F8E334: chain of loaded banks
SoundBank* g_lockedBankList = nullptr;        // 0x00F8E33C: chain guarded by the synth lock

// @func 0x006E3554 InitExternalMemory
// Clears the loader's bank lists and falls back to the default (error-reporting) memory
// functions when the game did not install its own.
void InitExternalMemory() {
    r8::g_firstLoadedBank = nullptr;  // 0x00F8E330
    g_bankList = nullptr;
    if (!g_externalAlloc) g_externalAlloc = DefaultExternalAlloc;
    if (!g_externalFree) g_externalFree = DefaultExternalFree;
}

namespace {
bool InChain(SoundBank* head, SoundBank* bank) {
    for (SoundBank* b = head; b; b = static_cast<SoundBank*>(BankLoadedEntry(b)))
        if (b == bank) return true;
    return false;
}
}  // namespace

// @func 0x006E3E88 IsUnknownBank
// True when `bank` is on neither loaded-bank chain.
bool IsUnknownBank(SoundBank* bank) {
    if (bank && bank != reinterpret_cast<SoundBank*>(-1) && InChain(g_bankList, bank)) return false;
    r8::ApiSynthLock();
    const bool found = InChain(g_lockedBankList, bank);
    r8::ApiSynthUnlock();
    return !found;
}

// @func 0x006E4838 SafeSNPrintf
// snprintf that always leaves the last byte of the buffer as a terminator; with no buffer
// it only measures.
int SafeSNPrintf(char* buffer, size_t size, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    int n;
    if (!buffer || size == 0) {
        n = std::vsnprintf(nullptr, 0, fmt, args);
    } else {
        buffer[size - 1] = '\0';
        n = std::vsnprintf(buffer, size - 1, fmt, args);
    }
    va_end(args);
    return n;
}

}  // namespace snd

// Sony SCREAM / MultiStream diagnostics: formatted error output, error-cause reporting and
// the default (unset) external memory hooks from src/common/loader.cpp.
#include "middleware/audio/SndLog.h"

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

}  // namespace snd

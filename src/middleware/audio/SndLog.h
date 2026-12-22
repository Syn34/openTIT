#pragma once

#include <cstddef>
#include <cstdint>

namespace snd {

using ErrorOutputFunc = void (*)(const char* text);
using ErrorCauseHandler = void (*)(int32_t cause, uint32_t a, uint32_t b, uint32_t c, uint32_t d);

void SetSilent(bool silent);
void SetErrorOutput(ErrorOutputFunc func);
void SetErrorCauseHandler(ErrorCauseHandler handler);

// The same way out for what is no error, such as the version lines at the start.
void InfoPrintf(const char* fmt, ...);
void ErrorPrintf(const char* fmt, ...);
void DebugPrintf(const char* fmt, ...);
// Formatted output only while grain tracing is enabled (r8::g_traceGrains).
void GrainTracePrintf(const char* fmt, ...);
void ReportErrorCause(int32_t cause, uint32_t a, uint32_t b, uint32_t c, uint32_t d);
int32_t UnsupportedRequest(void* context, void* unused, const uint8_t* request);

void* DefaultExternalAlloc(uint32_t size);
void DefaultExternalFree(void* block);
void InitExternalMemory();
using ExternalAllocFunc = void* (*)(uint32_t size);
using ExternalFreeFunc = void (*)(void* block);
extern ExternalAllocFunc g_externalAlloc;
extern ExternalFreeFunc g_externalFree;

struct SoundBank;
// Loaded bank chains (linked through BankLoadedEntry).
extern SoundBank* g_bankList;        // 0x00F8E334
extern SoundBank* g_lockedBankList;  // 0x00F8E33C
bool IsUnknownBank(SoundBank* bank);
int SafeSNPrintf(char* buffer, size_t size, const char* fmt, ...);

}  // namespace snd

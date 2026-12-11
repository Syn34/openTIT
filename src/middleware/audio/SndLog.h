#pragma once

#include <cstdint>

namespace snd {

using ErrorOutputFunc = void (*)(const char* text);
using ErrorCauseHandler = void (*)(int32_t cause, uint32_t a, uint32_t b, uint32_t c, uint32_t d);

void SetSilent(bool silent);
void SetErrorOutput(ErrorOutputFunc func);
void SetErrorCauseHandler(ErrorCauseHandler handler);

void ErrorPrintf(const char* fmt, ...);
void DebugPrintf(const char* fmt, ...);
void ReportErrorCause(int32_t cause, uint32_t a, uint32_t b, uint32_t c, uint32_t d);
int32_t UnsupportedRequest(void* context, void* unused, const uint8_t* request);

void* DefaultExternalAlloc(uint32_t size);
void DefaultExternalFree(void* block);

}  // namespace snd

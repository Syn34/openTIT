// openTIT - FIOS I/O trace lines. When tracing is on, the scheduler, cache
// and PSARC dearchiver report each step of an operation as one log line:
//   "<seconds>: <event> op $<id>, <details>"
// `opId` is the operation's serial number (-1 when there is none).
#pragma once

#include <cstdint>

namespace ape::fios::trace {

void SetEnabled(bool enabled);
bool IsEnabled();

// Generic I/O events (event column "I/O").
void IoAtOffset(int32_t opId, const char* what, uint64_t offset, const char* path);
void IoWithLength(int32_t opId, const char* what, uint64_t length, const char* path);
void IoText(int32_t opId, const char* what, const char* path);
void Event(int32_t opId, const char* event, const char* what, const char* detail);
void Retry(int32_t opId);
void MediaCheck(int32_t opId, int32_t error);

// PSARC archive events.
void PsarcOpen(int32_t opId, const char* path);
void PsarcClose(int32_t opId, const char* path);
void PsarcDecompressEnd(int32_t opId, const char* path);
void PsarcDecompressStart(int32_t opId, uint64_t offset, uint64_t length, const char* path);
void PsarcUncompressedRead(int32_t opId, uint64_t offset, uint64_t length, const char* path);
void PsarcCompressedRead(int32_t opId, uint64_t offset, uint64_t length, const char* path);
void PsarcCompressedCacheHit(int32_t opId, uint64_t offset, uint64_t length, const char* path);
void PsarcDecompressedCacheHit(int32_t opId, uint64_t offset, uint64_t length, const char* path);

// Disk cache events.
// A cache event without an operation (`event` names it, e.g. "cache-flushall").
void CacheEvent(const char* cacheId, uint64_t offset, uint64_t length, int32_t index, const char* event);
void CacheEvict(int32_t opId, uint64_t offset, uint64_t length, const char* cacheId, int32_t index);
void CacheHit(int32_t opId, uint64_t offset, uint64_t length, const char* cacheId, int32_t index);
void CachePrefetchHit(int32_t opId, uint64_t offset, uint64_t length, const char* cacheId, int32_t index);
void CacheFill(int32_t opId, bool prefetch, uint64_t offset, uint64_t length, const char* cacheId, int32_t index);

// Name of a CELL_FIOS_* error code ("UNKNOWN ERROR" when not a FIOS code).
const char* ErrorName(uint32_t error);
// "<phase> op $id, err = $code / NAME  path" once an operation finished.
void OpCompleted(int32_t opId, uint32_t error, const char* path);
// "<phase> op $id, KIND  off=..., len=...  path" when an operation enters a
// scheduler phase. `kind` indexes INIT..LOADPRX; length -1 = to end of file.
void OpPhase(const char* phase, int32_t opId, uint32_t kind, uint64_t offset, int64_t length, const char* path);

// Names of the two scheduler phases an operation is traced in.
const char* PhaseExecute();
const char* PhaseAccept();

} // namespace ape::fios::trace

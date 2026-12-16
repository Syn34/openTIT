// openTIT - FIOS I/O trace lines. See FiosTrace.h.
#include "ape/file/FiosTrace.h"

#include "ape/file/FiosPlatform.h"
#include "platform/Platform.h"

#include <atomic>

namespace ape::fios::trace {

namespace {

std::atomic<bool> g_enabled{false};

double NowSeconds() { return double(plat::GetSystemTimeUsec()) / 1000000.0; }

const char* Str(const char* text) { return text ? text : ""; }

void Range(int32_t opId, const char* event, uint64_t offset, uint64_t length, const char* path)
{
    platform::Log("%09.4f: %14s op $%08X, off=$%016llX, len=$%08llX,             %s\n", NowSeconds(), event,
                  uint32_t(opId), (unsigned long long)offset, (unsigned long long)length, Str(path));
}

void Cache(int32_t opId, const char* event, uint64_t offset, uint64_t length, const char* cacheId, int32_t index)
{
    platform::Log("%09.4f: %14s op $%08X, off=$%016llX, len=$%08llX, cacheID=%s, index=$%08X\n", NowSeconds(),
                  event, uint32_t(opId), (unsigned long long)offset, (unsigned long long)length, Str(cacheId),
                  uint32_t(index));
}

void PathOnly(int32_t opId, const char* event, const char* path)
{
    platform::Log("%09.4f: %14s op $%08X,                                                   %s\n", NowSeconds(), event,
                  uint32_t(opId), Str(path));
}

} // namespace

void SetEnabled(bool enabled) { g_enabled = enabled; }
bool IsEnabled() { return g_enabled; }

// @func 0x00604284 fios::trace::IoAtOffset
void IoAtOffset(int32_t opId, const char* what, uint64_t offset, const char* path)
{
    platform::Log("%09.4f: %14s op $%08X, %-14s off=$%016llX              %s\n", NowSeconds(), "I/O", uint32_t(opId),
                  Str(what), (unsigned long long)offset, Str(path));
}

// @func 0x006043A4 fios::trace::IoWithLength
void IoWithLength(int32_t opId, const char* what, uint64_t length, const char* path)
{
    platform::Log("%09.4f: %14s op $%08X, %-14s len=$%08llX                      %s\n", NowSeconds(), "I/O",
                  uint32_t(opId), Str(what), (unsigned long long)length, Str(path));
}

// @func 0x006044C4 fios::trace::IoText
void IoText(int32_t opId, const char* what, const char* path)
{
    platform::Log("%09.4f: %14s op $%08X, %-49s %s\n", NowSeconds(), "I/O", uint32_t(opId), Str(what), Str(path));
}

// @func 0x006045DC fios::trace::Event
void Event(int32_t opId, const char* event, const char* what, const char* detail)
{
    platform::Log("%09.4f: %14s op $%08X, %-49s %-30s\n", NowSeconds(), Str(event), uint32_t(opId), Str(what),
                  Str(detail));
}

// @func 0x00604BF4 fios::trace::Retry
void Retry(int32_t opId)
{
    platform::Log("%09.4f: %14s op $%08X, RETRY\n", NowSeconds(), "I/O", uint32_t(opId));
}

// @func 0x00604D04 fios::trace::MediaCheck
void MediaCheck(int32_t opId, int32_t error)
{
    platform::Log("%09.4f: %14s op $%08X, MEDIA CHECK caused by err = 0x%08X\n", NowSeconds(), "I/O", uint32_t(opId),
                  uint32_t(error));
}

// @func 0x00605A04 fios::trace::PsarcOpen
void PsarcOpen(int32_t opId, const char* path) { PathOnly(opId, "psarc-open", path); }
// @func 0x006058CC fios::trace::PsarcClose
void PsarcClose(int32_t opId, const char* path) { PathOnly(opId, "psarc-close", path); }
// @func 0x006046FC fios::trace::PsarcDecompressEnd
void PsarcDecompressEnd(int32_t opId, const char* path) { PathOnly(opId, "psarc-dend", path); }

// @func 0x00604834 fios::trace::PsarcDecompressStart
void PsarcDecompressStart(int32_t opId, uint64_t offset, uint64_t length, const char* path)
{
    Range(opId, "psarc-dstart", offset, length, path);
}
// @func 0x00604974 fios::trace::PsarcUncompressedRead
void PsarcUncompressedRead(int32_t opId, uint64_t offset, uint64_t length, const char* path)
{
    Range(opId, "psarc-uread", offset, length, path);
}
// @func 0x00604AB4 fios::trace::PsarcCompressedRead
void PsarcCompressedRead(int32_t opId, uint64_t offset, uint64_t length, const char* path)
{
    Range(opId, "psarc-cread", offset, length, path);
}
// @func 0x0060564C fios::trace::PsarcCompressedCacheHit
void PsarcCompressedCacheHit(int32_t opId, uint64_t offset, uint64_t length, const char* path)
{
    Range(opId, "psarc-cchit", offset, length, path);
}
// @func 0x0060578C fios::trace::PsarcDecompressedCacheHit
void PsarcDecompressedCacheHit(int32_t opId, uint64_t offset, uint64_t length, const char* path)
{
    Range(opId, "psarc-dchit", offset, length, path);
}

// @func 0x00604E18 fios::trace::CacheEvict
void CacheEvict(int32_t opId, uint64_t offset, uint64_t length, const char* cacheId, int32_t index)
{
    Cache(opId, "cache-evict", offset, length, cacheId, index);
}
// @func 0x00604F40 fios::trace::CacheHit
void CacheHit(int32_t opId, uint64_t offset, uint64_t length, const char* cacheId, int32_t index)
{
    Cache(opId, "cache-hit", offset, length, cacheId, index);
}
// @func 0x00605B3C fios::trace::CachePrefetchHit
void CachePrefetchHit(int32_t opId, uint64_t offset, uint64_t length, const char* cacheId, int32_t index)
{
    Cache(opId, "cache-pref-hit", offset, length, cacheId, index);
}
// @func 0x00605C64 fios::trace::CacheFill
// The console reads the prefetch flag from the operation (kind 2 = prefetch).
void CacheFill(int32_t opId, bool prefetch, uint64_t offset, uint64_t length, const char* cacheId, int32_t index)
{
    Cache(opId, prefetch ? "cache-pref-fil" : "cache-fill", offset, length, cacheId, index);
}

// @func 0x0060563C fios::trace::PhaseExecute
const char* PhaseExecute() { return "execute"; }
// @func 0x00605644 fios::trace::PhaseAccept
const char* PhaseAccept() { return "accept"; }

} // namespace ape::fios::trace

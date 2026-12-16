// openTIT - FIOS scheduler cache on disk (the console's "HDD cache").
//
// On the PS3 the scheduler cache could keep its blocks on the system HDD
// (/dev_hdd0 or /dev_hdd1) so they survive between runs: a cache directory
// holds an index file "cache.idx" and one data file per block
// ("cach%04X.dat"; a single "cache.dat" in the one-file layout). The PC
// version keeps the same layout under a host cache directory.
//
// A cached file is identified by the MD5 digest of its path and stamped with
// its modification time and size when a block is filled; a block whose file
// has changed since is ignored and the file's blocks are flushed
// ("auto-flushed ... because mod date changed"). Blocks are replaced least
// recently used, sharing the slot bookkeeping of the RAM cache (FiosCache.h).
#pragma once

#include "ape/file/FiosCache.h"

#include <condition_variable>
#include <cstdio>
#include <cstdint>
#include <functional>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <vector>

namespace ape::fios::cache {

class DiskCache {
public:
    using FillFunction = BlockCache::FillFunction;

    // A cache of `blockCount` blocks of `blockSize` bytes in host directory
    // `directory`. Existing cache files with the same geometry are reused.
    DiskCache(const std::string& directory, uint32_t blockSize, int blockCount);
    ~DiskCache();
    DiskCache(const DiskCache&) = delete;
    DiskCache& operator=(const DiskCache&) = delete;

    // False when the directory could not be used (the cache is then off and
    // Read goes straight to `fill`).
    bool IsValid() const { return m_valid; }
    const std::string& Directory() const { return m_directory; }

    // Serves a read of `path` (current modification time / size `modTime`,
    // `fileSize`) through the cache. Returns the bytes copied.
    size_t Read(const char* path, int64_t modTime, int64_t fileSize, uint64_t offset, void* dst, uint64_t length,
                uint16_t opFlags, const FillFunction& fill, int32_t opId = -1);
    // True when every block of [offset, offset + length) of `path` is cached.
    bool IsRangeCached(const char* path, uint64_t offset, uint64_t length);
    // Drops the blocks of `path` / every block.
    void Flush(const char* path);
    void FlushAll();
    void PrintStatistics() const;

    // The host directory a cache path stands for; empty (cache disabled) when
    // it cannot be created or the disk has less room than the cache needs.
    static std::string ResolveDirectory(const std::string& directory, uint64_t requiredBytes);

private:
    // Per cached file: digest, stamps of the version whose blocks are held,
    // last access. Kept sorted by digest.
    struct FileRecord {
        uint8_t digest[16] = {};
        int64_t modTime = 0;
        int64_t size = 0;
        uint64_t lastAccess = 0;
        uint32_t blocks = 0;
    };

    bool OpenOrCreate();
    bool LoadIndex();
    bool WriteIndex();
    std::string BlockFileName(int index) const;
    std::string FilePath(const std::string& name) const;
    // Opens `name` in the cache directory (C stdio mode); logs failures.
    std::FILE* OpenCacheFile(const std::string& name, const char* mode) const;

    FileRecord* FindFile(const uint8_t digest[16], bool touch);
    FileRecord& AddFile(const uint8_t digest[16], int64_t modTime, int64_t size);
    void RemoveFile(const uint8_t digest[16]);
    void UpdateFile(const char* path, int64_t modTime, int64_t size);

    int FindBlock(const uint8_t digest[16], int64_t blockOffset) const;
    void WaitWhileFilling(int index, std::unique_lock<std::shared_mutex>& guard);
    int ReclaimBlock(const char* reason);
    bool WriteBlock(int index, const void* data, uint32_t bytes, int32_t opId);
    bool DeleteBlock(int index);
    size_t ReadBlock(int index, const char* path, int64_t modTime, int64_t fileSize, void* dst);
    size_t FillBlock(int index, const char* path, const uint8_t digest[16], int64_t blockOffset, int64_t modTime,
                     int64_t fileSize, const FillFunction& fill, void* dst, int32_t opId);

    std::string m_directory;
    bool m_valid = false;
    CacheState m_state;
    std::vector<BlockSlot> m_slots;
    std::vector<uint32_t> m_blockBytes;      // bytes held by each block
    std::vector<FileRecord> m_files;
    uint64_t m_clock = kSlot_Filling;
    uint64_t m_hits = 0, m_misses = 0, m_fills = 0, m_hitBytes = 0, m_fillBytes = 0;
    mutable std::shared_mutex m_lock;         // "cache_rwlock"
    std::condition_variable_any m_filled;
};

} // namespace ape::fios::cache

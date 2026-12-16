// openTIT - the FIOS cache media layer: a media filter that serves reads of
// the files below it through a block cache (cache::BlockCache). On the
// console it could keep its blocks in RAM or in a cache directory on the HDD;
// the PC layer always caches in RAM.
#pragma once

#include "ape/file/Fios.h"
#include "ape/file/FiosCache.h"

#include <memory>

namespace ape::fios {

class CacheMedia : public MediaLayer {
public:
    // `blockCount` blocks of `blockSize` bytes over `lower`.
    CacheMedia(Media* lower, int blockCount, uint32_t blockSize);
    ~CacheMedia() override;

    // Opens through the lower media; reads of the returned file go through
    // the cache (writes bypass it and flush the file's cached blocks).
    std::unique_ptr<plat::File> Open(const std::string& path, uint32_t openFlags) override;

    bool IsValid() const { return m_cache != nullptr; }
    cache::BlockCache* Cache() const { return m_cache.get(); }

private:
    std::shared_ptr<cache::BlockCache> m_cache;
};

// Creates `path` and any missing parent directories through `scheduler`'s
// stat / create-directory operations (the cache layer makes its HDD cache
// directory this way). kError_None when the directory exists afterwards.
uint32_t CreateDirectories(Scheduler* scheduler, const char* path);

} // namespace ape::fios

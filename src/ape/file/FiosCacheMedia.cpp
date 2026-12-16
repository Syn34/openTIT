// openTIT - FIOS cache media layer. See FiosCacheMedia.h.
#include "ape/file/FiosCacheMedia.h"

#include "ape/file/FiosPlatform.h"
#include "platform/Platform.h"

namespace ape::fios {

namespace {

// A file of the lower media whose reads go through the cache.
class CachedFile final : public plat::File {
public:
    CachedFile(std::unique_ptr<plat::File> file, std::shared_ptr<cache::BlockCache> blockCache, std::string path,
               bool writable)
        : m_file(std::move(file)), m_cache(std::move(blockCache)), m_path(std::move(path)), m_writable(writable)
    {
    }

    size_t Read(void* dst, size_t bytes) override
    {
        if (m_writable) {
            const size_t got = m_file->Read(dst, bytes);
            m_position += int64_t(got);
            return got;
        }
        plat::File* file = m_file.get();
        auto fill = [file](uint64_t offset, void* out, size_t length) -> size_t {
            return file->Seek(int64_t(offset), 0) ? file->Read(out, length) : 0;
        };
        const size_t got = m_cache->Read(m_path.c_str(), 0, file->Size(), uint64_t(m_position), dst, bytes, 0, fill);
        m_position += int64_t(got);
        return got;
    }

    size_t Write(const void* src, size_t bytes) override
    {
        m_cache->Flush(m_path.c_str());
        if (!m_file->Seek(m_position, 0))
            return 0;
        const size_t put = m_file->Write(src, bytes);
        m_position += int64_t(put);
        return put;
    }

    bool Seek(int64_t offset, int whence) override
    {
        int64_t base = 0;
        if (whence == 1)
            base = m_position;
        else if (whence == 2)
            base = m_file->Size();
        if (base + offset < 0)
            return false;
        m_position = base + offset;
        return m_writable ? m_file->Seek(m_position, 0) : true;
    }

    int64_t Tell() const override { return m_position; }
    int64_t Size() const override { return m_file->Size(); }

private:
    std::unique_ptr<plat::File> m_file;
    std::shared_ptr<cache::BlockCache> m_cache;
    std::string m_path;
    bool m_writable;
    int64_t m_position = 0;
};

} // namespace

// @func 0x005E87D0 fios::cache::cache
CacheMedia::CacheMedia(Media* lower, int blockCount, uint32_t blockSize) : MediaLayer("cache", lower)
{
    if (blockCount <= 0 || blockSize == 0) {
        platform::Log("cache(%lux%lu) failed to initialize: couldn't allocate %lu bytes for index\n",
                      (unsigned long)blockCount, (unsigned long)blockSize, 0ul);
        return;
    }
    m_cache = std::make_shared<cache::BlockCache>(blockSize, blockCount);
}

// @func 0x005E91F8 fios::cache::~cache
// @func 0x005E92AC fios::cache::~cache (copy)
// @func 0x005E8704 fios::cache::~cache (deleting)
CacheMedia::~CacheMedia() = default;

std::unique_ptr<plat::File> CacheMedia::Open(const std::string& path, uint32_t openFlags)
{
    std::unique_ptr<plat::File> file = MediaLayer::Open(path, openFlags);
    if (!file || !m_cache)
        return file;
    return std::make_unique<CachedFile>(std::move(file), m_cache, path, (openFlags & kOpen_Write) != 0);
}

// @func 0x005E9A9C fios::cache::createDirectories
// Each path prefix ending at a '/' (and the whole path) is checked with a
// stat; a missing one is created. Failures are logged with the prefix.
uint32_t CreateDirectories(Scheduler* scheduler, const char* path)
{
    if (!scheduler || !path || !*path)
        return kError_BadPath;
    const std::string full = path;
    size_t next = full.find('/', 1);
    for (;;) {
        const std::string prefix = full.substr(0, next);
        StatInfo stat;
        const uint32_t statError = scheduler->WaitAndDelete(scheduler->StatFile(nullptr, prefix.c_str(), &stat));
        if (statError == kError_BadPath) {
            const uint32_t error = scheduler->WaitAndDelete(scheduler->MakeDirectory(nullptr, prefix.c_str()));
            if (error != kError_None) {
                platform::Log("createDirectories: couldn't create '%s' when creating '%s'. err = %d\n",
                              prefix.c_str(), path, int(error));
                return error;
            }
        } else if (statError != kError_None) {
            platform::Log("createDirectories: couldn't stat '%s' when creating '%s'. err = %d\n", prefix.c_str(),
                          path, int(statError));
            return statError;
        }
        if (next == std::string::npos)
            return kError_None;
        next = full.find('/', next + 1);
    }
}

} // namespace ape::fios

// openTIT - FIOS scheduler cache on disk. See FiosDiskCache.h.
#include "ape/file/FiosDiskCache.h"

#include "ape/file/FiosPlatform.h"
#include "ape/file/FiosTrace.h"
#include "platform/UserFiles.h"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <filesystem>
#include <system_error>

namespace ape::fios::cache {

namespace {

namespace fs = std::filesystem;

constexpr uint32_t kIndexMagic = 0x464F4943;   // "FIOC"
constexpr uint32_t kIndexVersion = 1;
const char* const kIndexName = "cache.idx";
const char* const kCacheId = "HDD cache";

template <typename T>
bool Put(std::FILE* file, const T& value)
{
    return std::fwrite(&value, sizeof(T), 1, file) == 1;
}

template <typename T>
bool Get(std::FILE* file, T& value)
{
    return std::fread(&value, sizeof(T), 1, file) == 1;
}

int CompareDigests(const uint8_t a[16], const uint8_t b[16])
{
    return std::memcmp(a, b, 16);
}

} // namespace

// @func 0x005E8418 fios::schedulercache::resolveCacheDirectory
// The console resolves the cache path and only accepts the system HDD; here
// any host directory is fine once it exists. A disk without room for the
// whole cache disables it.
std::string DiskCache::ResolveDirectory(const std::string& directory, uint64_t requiredBytes)
{
    if (directory.empty()) {
        platform::Log("FIOS cache couldn't resolve %s! Cache is disabled.\n", directory.c_str());
        return {};
    }
    std::error_code error;
    fs::create_directories(directory, error);
    if (!fs::is_directory(directory, error)) {
        platform::Log("FIOS cache couldn't resolve %s! Cache is disabled.\n", directory.c_str());
        return {};
    }
    const fs::space_info space = fs::space(directory, error);
    if (!error && space.available < requiredBytes) {
        // Room already taken by our own files counts as available.
        uint64_t own = 0;
        for (const auto& entry : fs::directory_iterator(directory, error)) {
            if (entry.is_regular_file(error))
                own += entry.file_size(error);
        }
        if (space.available + own < requiredBytes) {
            platform::Log("FIOS schedulercache - ERROR - disk full, %s is limited to %llu bytes\n",
                          directory.c_str(), (unsigned long long)(space.available + own));
            return {};
        }
    }
    return fs::absolute(directory, error).string();
}

// @func 0x005EB938 fios::schedulercache::schedulercache
// Sets up the block table and file lookup table, creates the directory and
// opens (or creates) the index and block files.
DiskCache::DiskCache(const std::string& directory, uint32_t blockSize, int blockCount)
{
    if (blockSize == 0 || blockCount <= 0) {
        platform::Log("FIOS cache couldn't allocate I/O buffers\n");
        return;
    }
    m_slots.resize(size_t(blockCount));
    m_blockBytes.assign(size_t(blockCount), 0);
    m_state.blockSize = blockSize;
    m_state.blockCount = blockCount;
    m_state.slots = m_slots.data();
    m_directory = ResolveDirectory(directory, uint64_t(blockSize) * uint64_t(blockCount));
    if (m_directory.empty())
        return;
    m_valid = OpenOrCreate();
}

// @func 0x005EBEB4 fios::schedulercache::~schedulercache
// @func 0x005EBCB0 fios::schedulercache::~schedulercache (deleting)
// The index is written back so the blocks are found next run.
DiskCache::~DiskCache()
{
    if (!m_valid)
        return;
    std::unique_lock<std::shared_mutex> guard(m_lock);
    WriteIndex();
    guard.unlock();
    PrintStatistics();
}

std::string DiskCache::FilePath(const std::string& name) const
{
    return m_directory + "/" + name;
}

std::string DiskCache::BlockFileName(int index) const
{
    char name[32];
    std::snprintf(name, sizeof(name), "cach%04X.dat", unsigned(index));
    return name;
}

// @func 0x005E8978 fios::schedulercache::openCacheFile
std::FILE* DiskCache::OpenCacheFile(const std::string& name, const char* mode) const
{
    const std::string path = FilePath(name);
    std::FILE* file = plat::OpenHostFile(path, mode);
    if (!file && std::strchr(mode, 'w'))
        platform::Log("FIOS openCacheFile('%s') failed, err = %d\n", path.c_str(), errno);
    return file;
}

// @func 0x005EB0E8 fios::schedulercache::openOrCreateCacheFiles
// An index with this cache's geometry is reused; anything else is thrown
// away together with the block files it described.
bool DiskCache::OpenOrCreate()
{
    std::unique_lock<std::shared_mutex> guard(m_lock);
    if (LoadIndex()) {
        platform::Log("Reusing existing disk-based cache files\n");
        return true;
    }
    platform::Log("Creating new disk-based cache files\n");
    std::error_code error;
    for (int i = 0; i < m_state.blockCount; ++i) {
        const std::string path = FilePath(BlockFileName(i));
        if (fs::exists(path, error) && !fs::remove(path, error))
            platform::Log("FIOS failed deleting invalid cache file '%s', err = %d\n", path.c_str(), error.value());
    }
    std::fill(m_slots.begin(), m_slots.end(), BlockSlot());
    std::fill(m_blockBytes.begin(), m_blockBytes.end(), 0u);
    m_files.clear();
    if (!WriteIndex()) {
        platform::Log("FIOS failed writing cache header for %s, err = %d\n", FilePath(kIndexName).c_str(), errno);
        return false;
    }
    return true;
}

// @func 0x005E9F54 fios::schedulercache::loadIndex
// Reads the header, the block descriptors and the file descriptors. Blocks
// whose data file is missing or short are dropped. Lock held.
bool DiskCache::LoadIndex()
{
    std::FILE* file = OpenCacheFile(kIndexName, "rb");
    if (!file)
        return false;
    uint32_t magic = 0, version = 0, blockSize = 0, fileCount = 0;
    int32_t blockCount = 0;
    uint64_t clock = 0;
    bool ok = Get(file, magic) && Get(file, version) && Get(file, blockSize) && Get(file, blockCount) &&
              Get(file, fileCount) && Get(file, clock);
    if (!ok || magic != kIndexMagic || version != kIndexVersion || blockSize != m_state.blockSize ||
        blockCount != m_state.blockCount) {
        if (!ok)
            platform::Log("FIOS failed reading cache header for %s, err = %d\n", FilePath(kIndexName).c_str(), errno);
        std::fclose(file);
        return false;
    }
    for (int i = 0; ok && i < blockCount; ++i) {
        BlockSlot& slot = m_slots[size_t(i)];
        ok = Get(file, slot.useStamp) && Get(file, slot.fileModTime) && Get(file, slot.fileSize) &&
             Get(file, slot.fileOffset) && Get(file, slot.flags) && Get(file, slot.digest) &&
             Get(file, m_blockBytes[size_t(i)]);
        if (!ok)
            platform::Log("FIOS cache descriptor[%d] load failed, err = %d\n", i, errno);
    }
    m_files.clear();
    for (uint32_t i = 0; ok && i < fileCount; ++i) {
        FileRecord record;
        ok = Get(file, record.digest) && Get(file, record.modTime) && Get(file, record.size) &&
             Get(file, record.lastAccess) && Get(file, record.blocks);
        if (ok)
            m_files.push_back(record);
    }
    std::fclose(file);
    if (!ok)
        return false;
    std::sort(m_files.begin(), m_files.end(),
              [](const FileRecord& a, const FileRecord& b) { return CompareDigests(a.digest, b.digest) < 0; });
    m_clock = std::max(clock, kSlot_Filling);
    std::error_code error;
    for (int i = 0; i < blockCount; ++i) {
        BlockSlot& slot = m_slots[size_t(i)];
        if (slot.useStamp == kSlot_Filling)
            slot = BlockSlot();   // a fill that never finished
        if (slot.useStamp == kSlot_Free)
            continue;
        const std::string path = FilePath(BlockFileName(i));
        const uint64_t onDisk = fs::exists(path, error) ? fs::file_size(path, error) : 0;
        if (error || onDisk < m_blockBytes[size_t(i)]) {
            slot = BlockSlot();
            m_blockBytes[size_t(i)] = 0;
        }
    }
    return true;
}

bool DiskCache::WriteIndex()
{
    std::FILE* file = OpenCacheFile(kIndexName, "wb");
    if (!file)
        return false;
    bool ok = Put(file, kIndexMagic) && Put(file, kIndexVersion) && Put(file, m_state.blockSize) &&
              Put(file, m_state.blockCount) && Put(file, uint32_t(m_files.size())) && Put(file, m_clock);
    for (int i = 0; ok && i < m_state.blockCount; ++i) {
        const BlockSlot& slot = m_slots[size_t(i)];
        ok = Put(file, slot.useStamp) && Put(file, slot.fileModTime) && Put(file, slot.fileSize) &&
             Put(file, slot.fileOffset) && Put(file, slot.flags) && Put(file, slot.digest) &&
             Put(file, m_blockBytes[size_t(i)]);
    }
    for (size_t i = 0; ok && i < m_files.size(); ++i) {
        const FileRecord& record = m_files[i];
        ok = Put(file, record.digest) && Put(file, record.modTime) && Put(file, record.size) &&
             Put(file, record.lastAccess) && Put(file, record.blocks);
    }
    ok = std::fflush(file) == 0 && ok;
    std::fclose(file);
    if (!ok)
        platform::Log("FIOS cache index fsync failed, err = %d\n", errno);
    return ok;
}

// @func 0x005E8FDC fios::schedulercache::findFileDescriptor
// Binary search by digest; `touch` records the access time.
DiskCache::FileRecord* DiskCache::FindFile(const uint8_t digest[16], bool touch)
{
    auto it = std::lower_bound(m_files.begin(), m_files.end(), digest, [](const FileRecord& r, const uint8_t* d) {
        return CompareDigests(r.digest, d) < 0;
    });
    if (it == m_files.end() || CompareDigests(it->digest, digest) != 0)
        return nullptr;
    if (touch)
        it->lastAccess = platform::CurrentTimeNs();
    return &*it;
}

// @func 0x005E8AB8 fios::schedulercache::addFileDescriptor
// Sorted insert; an existing descriptor is updated in place.
DiskCache::FileRecord& DiskCache::AddFile(const uint8_t digest[16], int64_t modTime, int64_t size)
{
    auto it = std::lower_bound(m_files.begin(), m_files.end(), digest, [](const FileRecord& r, const uint8_t* d) {
        return CompareDigests(r.digest, d) < 0;
    });
    if (it == m_files.end() || CompareDigests(it->digest, digest) != 0) {
        FileRecord record;
        std::memcpy(record.digest, digest, 16);
        it = m_files.insert(it, record);
    }
    it->modTime = modTime;
    it->size = size;
    it->lastAccess = platform::CurrentTimeNs();
    return *it;
}

// @func 0x005E8D50 fios::schedulercache::removeFileDescriptor
void DiskCache::RemoveFile(const uint8_t digest[16])
{
    auto it = std::lower_bound(m_files.begin(), m_files.end(), digest, [](const FileRecord& r, const uint8_t* d) {
        return CompareDigests(r.digest, d) < 0;
    });
    if (it == m_files.end() || CompareDigests(it->digest, digest) != 0) {
        platform::Log("FIOS cache lookup no existing descriptor on remove\n");
        return;
    }
    m_files.erase(it);
}

// @func 0x005E90DC fios::schedulercache::updateFileDescriptor
// Records the stamps of the version of `path` being cached now.
void DiskCache::UpdateFile(const char* path, int64_t modTime, int64_t size)
{
    const platform::Digest digest = platform::PathDigest(path);
    AddFile(digest.bytes, std::max<int64_t>(modTime, 1), std::max<int64_t>(size, 1));
}

// @func 0x005E9360 fios::schedulercache::findBlock
int DiskCache::FindBlock(const uint8_t digest[16], int64_t blockOffset) const
{
    for (size_t i = 0; i < m_slots.size(); ++i) {
        const BlockSlot& slot = m_slots[i];
        if (slot.useStamp != kSlot_Free && slot.fileOffset == blockOffset &&
            std::memcmp(slot.digest, digest, 16) == 0)
            return int(i);
    }
    return -1;
}

// @func 0x005E97D8 fios::schedulercache::isRangeCached
bool DiskCache::IsRangeCached(const char* path, uint64_t offset, uint64_t length)
{
    if (!m_valid)
        return false;
    IoRequest iop;
    iop.offset = int64_t(offset);
    iop.length = int64_t(length);
    const platform::Digest digest = platform::PathDigest(path);
    std::shared_lock<std::shared_mutex> guard(m_lock);
    const int count = CountBlocks(m_state, iop);
    for (int i = 0; i < count; ++i) {
        BlockSpan span;
        GetBlockSpan(m_state, iop, i, span);
        const int index = FindBlock(digest.bytes, span.blockOffset);
        if (index < 0 || m_slots[size_t(index)].useStamp == kSlot_Filling)
            return false;
    }
    return true;
}

// @func 0x005E85DC fios::schedulercache::waitForBlock
// Another thread is filling the block: wait until it is done.
void DiskCache::WaitWhileFilling(int index, std::unique_lock<std::shared_mutex>& guard)
{
    m_filled.wait(guard, [this, index] { return m_slots[size_t(index)].useStamp != kSlot_Filling; });
}

// @func 0x005E9C9C fios::schedulercache::reclaimBlock
// Picks the least recently used block (a free one first) and empties it.
// Lock held.
int DiskCache::ReclaimBlock(const char* reason)
{
    const int index = SelectVictim(m_state, true);
    BlockSlot& slot = m_slots[size_t(index)];
    if (slot.useStamp != kSlot_Free) {
        if (trace::IsEnabled())
            trace::CacheEvict(-1, uint64_t(slot.fileOffset), m_blockBytes[size_t(index)], kCacheId, index);
        if (FileRecord* record = FindFile(slot.digest, false)) {
            if (record->blocks > 0 && --record->blocks == 0)
                RemoveFile(slot.digest);
        }
        DeleteBlock(index);
        (void)reason;   // "cache-flushprt": traced as an eviction above
    }
    return index;
}

// @func 0x005EA5FC fios::schedulercache::writeBlock
bool DiskCache::WriteBlock(int index, const void* data, uint32_t bytes, int32_t opId)
{
    std::FILE* file = OpenCacheFile(BlockFileName(index), "wb");
    bool ok = file != nullptr;
    if (file) {
        ok = std::fwrite(data, 1, bytes, file) == bytes;
        ok = std::fflush(file) == 0 && ok;
        std::fclose(file);
    }
    if (!ok) {
        platform::Log("FIOS cache block[%d] write failed: err = %d\n", index, errno);
        return false;
    }
    if (trace::IsEnabled())
        trace::CacheFill(opId, false, uint64_t(m_slots[size_t(index)].fileOffset), bytes, kCacheId, index);
    return true;
}

// @func 0x005EAC90 fios::schedulercache::deleteBlock
// Removes the block's data file and frees its descriptor. Lock held.
bool DiskCache::DeleteBlock(int index)
{
    std::error_code error;
    const std::string path = FilePath(BlockFileName(index));
    if (fs::exists(path, error) && !fs::remove(path, error)) {
        platform::Log("FIOS cache block[%d] delete failed, err = %d\n", index, error.value());
        return false;
    }
    m_slots[size_t(index)] = BlockSlot();
    m_blockBytes[size_t(index)] = 0;
    return true;
}

// @func 0x005EA8F4 fios::schedulercache::flushAll
void DiskCache::FlushAll()
{
    if (!m_valid)
        return;
    std::unique_lock<std::shared_mutex> guard(m_lock);
    if (trace::IsEnabled())
        trace::CacheEvent(kCacheId, 0, 0, 0, "cache-flushall");
    for (int i = 0; i < m_state.blockCount; ++i) {
        if (m_slots[size_t(i)].useStamp == kSlot_Free)
            continue;
        WaitWhileFilling(i, guard);
        if (trace::IsEnabled())
            trace::CacheEvict(-1, uint64_t(m_slots[size_t(i)].fileOffset), m_blockBytes[size_t(i)], kCacheId, i);
        DeleteBlock(i);
    }
    m_files.clear();
    if (!WriteIndex())
        platform::Log("FIOS cache index mass flush failed, err = %d\n", errno);
}

void DiskCache::Flush(const char* path)
{
    if (!m_valid)
        return;
    const platform::Digest digest = platform::PathDigest(path);
    std::unique_lock<std::shared_mutex> guard(m_lock);
    for (int i = 0; i < m_state.blockCount; ++i) {
        BlockSlot& slot = m_slots[size_t(i)];
        if (slot.useStamp == kSlot_Free || std::memcmp(slot.digest, digest.bytes, 16) != 0)
            continue;
        WaitWhileFilling(i, guard);
        DeleteBlock(i);
    }
    if (FindFile(digest.bytes, false))
        RemoveFile(digest.bytes);
}

// @func 0x005EC0C8 fios::schedulercache::readBlock
// Reads a cached block back; a block recorded for another version of the
// file is ignored (and freed). Returns the bytes read, 0 when unusable.
size_t DiskCache::ReadBlock(int index, const char* path, int64_t modTime, int64_t fileSize, void* dst)
{
    BlockSlot& slot = m_slots[size_t(index)];
    const char* reason = nullptr;
    if (modTime < 0 || fileSize < 0)
        reason = "stat failed";
    else if (slot.fileModTime != std::max<int64_t>(modTime, 1))
        reason = "mod date changed";
    else if (slot.fileSize != std::max<int64_t>(fileSize, 1))
        // NOTE: the console compares the creation date; host file systems do
        // not all keep one, so the size stands in for it.
        reason = "creation date changed";
    if (reason) {
        platform::Log("FIOS cache block[%d] for '%s' ignored because %s\n", index, path, reason);
        DeleteBlock(index);
        return 0;
    }
    std::FILE* file = OpenCacheFile(BlockFileName(index), "rb");
    size_t got = 0;
    if (file) {
        got = std::fread(dst, 1, m_blockBytes[size_t(index)], file);
        std::fclose(file);
    }
    if (got != m_blockBytes[size_t(index)]) {
        platform::Log("FIOS cache block[%d] read failed: err = %d\n", index, errno);
        DeleteBlock(index);
        return 0;
    }
    return got;
}

// @func 0x005EC5C0 fios::schedulercache::fillBlock
// Reads one block from the source into `dst` and stores it in block
// `index` (marked as filling meanwhile; the lock is dropped for the I/O).
size_t DiskCache::FillBlock(int index, const char* path, const uint8_t digest[16], int64_t blockOffset,
                            int64_t modTime, int64_t fileSize, const FillFunction& fill, void* dst, int32_t opId)
{
    BlockSlot& slot = m_slots[size_t(index)];
    slot.useStamp = kSlot_Filling;
    slot.fileOffset = blockOffset;
    std::memcpy(slot.digest, digest, 16);
    m_lock.unlock();
    const size_t got = fill(uint64_t(blockOffset), dst, m_state.blockSize);
    const bool stored = got != 0 && WriteBlock(index, dst, uint32_t(got), opId);
    m_lock.lock();
    if (!stored) {
        if (got != 0)
            platform::Log("FIOS cache got a write error closing %s after fill\n", path);
        m_slots[size_t(index)] = BlockSlot();
        m_blockBytes[size_t(index)] = 0;
    } else {
        slot.fileModTime = std::max<int64_t>(modTime, 1);
        slot.fileSize = std::max<int64_t>(fileSize, 1);
        slot.useStamp = ++m_clock;
        m_blockBytes[size_t(index)] = uint32_t(got);
        UpdateFile(path, modTime, fileSize);
        if (FileRecord* record = FindFile(digest, false))
            ++record->blocks;
        ++m_fills;
        m_fillBytes += got;
    }
    m_filled.notify_all();
    return got;
}

// @func 0x005ED9C4 fios::schedulercache::executeRead
// Files that changed since their blocks were cached are flushed first
// ("auto-flushed"). Each block is then served from disk when cached, else
// filled from the source and stored.
size_t DiskCache::Read(const char* path, int64_t modTime, int64_t fileSize, uint64_t offset, void* dst,
                       uint64_t length, uint16_t opFlags, const FillFunction& fill, int32_t opId)
{
    IoRequest iop;
    iop.offset = int64_t(offset);
    iop.length = int64_t(length);
    iop.opFlags = opFlags;
    if (!m_valid || !IsCacheable(m_state, iop))
        return fill(offset, dst, size_t(length));

    const platform::Digest digest = platform::PathDigest(path);
    std::unique_lock<std::shared_mutex> guard(m_lock);
    if (FileRecord* record = FindFile(digest.bytes, true)) {
        const char* reason = nullptr;
        if (record->modTime != std::max<int64_t>(modTime, 1))
            reason = "mod date changed";
        else if (record->size != std::max<int64_t>(fileSize, 1))
            reason = "creation date changed";
        if (reason) {
            platform::Log("FIOS cache auto-flushed '%s' because %s at open\n", path, reason);
            guard.unlock();
            Flush(path);
            guard.lock();
        }
    }

    std::vector<uint8_t> block(m_state.blockSize);
    auto* out = static_cast<uint8_t*>(dst);
    size_t copied = 0;
    const int count = CountBlocks(m_state, iop);
    for (int i = 0; i < count; ++i) {
        BlockSpan span;
        GetBlockSpan(m_state, iop, i, span);
        int index = FindBlock(digest.bytes, span.blockOffset);
        if (index >= 0)
            WaitWhileFilling(index, guard);
        index = FindBlock(digest.bytes, span.blockOffset);
        size_t held = 0;
        if (index >= 0)
            held = ReadBlock(index, path, modTime, fileSize, block.data());
        const bool hit = held != 0;
        if (hit) {
            ++m_hits;
            m_slots[size_t(index)].useStamp = ++m_clock;
            if (trace::IsEnabled())
                trace::CacheHit(opId, uint64_t(span.blockOffset), held, kCacheId, index);
        } else {
            ++m_misses;
            index = ReclaimBlock("cache-flushprt");
            held = FillBlock(index, path, digest.bytes, span.blockOffset, modTime, fileSize, fill, block.data(), opId);
            if (held == 0)
                break;
        }
        if (span.offsetInBlock >= held)
            break;
        const size_t n = std::min<size_t>(span.length, held - span.offsetInBlock);
        std::memcpy(out + copied, block.data() + span.offsetInBlock, n);
        copied += n;
        if (hit)
            m_hitBytes += n;
        if (n < span.length)
            break;
    }
    return copied;
}

void DiskCache::PrintStatistics() const
{
    std::shared_lock<std::shared_mutex> guard(m_lock);
    platform::Log("Scheduler cache statistics:\n  Cache hits:   %-8lu\n  Cache misses: %-8lu\n  Cache fills:  %-8lu\n",
                  (unsigned long)m_hits, (unsigned long)m_misses, (unsigned long)m_fills);
}

} // namespace ape::fios::cache

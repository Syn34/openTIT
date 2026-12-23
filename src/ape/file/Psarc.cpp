// openTIT - PlayStation archive (.psarc) reader and host file streams.
#include "ape/file/Psarc.h"

#include "ape/file/FiosDecompressor.h"
#include "ape/file/Fios.h"
#include "ape/file/FiosPlatform.h"
#include "ape/file/FiosTrace.h"
#include "ape/file/Inflate.h"
#include "ape/file/Md5.h"
#include "platform/Platform.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

namespace ape::file {

// ---------------------------------------------------------------------------
// Host streams and path helpers
// ---------------------------------------------------------------------------
namespace {

class HostStream final : public FileStream {
public:
    HostStream(std::unique_ptr<plat::File> file, const char* path) : m_file(std::move(file))
    {
        m_path = path ? path : "";
    }
    size_t ReadAt(uint64_t offset, void* dst, size_t bytes) override
    {
        if (!m_file->Seek((int64_t)offset, SEEK_SET))
            return 0;
        return m_file->Read(dst, bytes);
    }
    size_t WriteAt(uint64_t offset, const void* src, size_t bytes) override
    {
        if (!m_file->Seek((int64_t)offset, SEEK_SET))
            return 0;
        return m_file->Write(src, bytes);
    }
    uint64_t Size() const override { return (uint64_t)m_file->Size(); }

private:
    std::unique_ptr<plat::File> m_file;
};

} // namespace

// ---------------------------------------------------------------------------
// TOC primitives
// ---------------------------------------------------------------------------
namespace psarc {

// @func 0x0060C7D0 fios::psarc::ReadBigEndian
uint64_t ReadBigEndian(const uint8_t* p, int bytes)
{
    uint64_t v = 0;
    for (int i = 0; i < bytes; ++i)
        v = (v << 8) | p[i];
    return v;
}

void Header::Decode(const uint8_t* b)
{
    std::memcpy(magic, b, 4);
    major = uint16_t(ReadBigEndian(b + 4, 2));
    minor = uint16_t(ReadBigEndian(b + 6, 2));
    std::memcpy(compression, b + 8, 4);
    tocLength = uint32_t(ReadBigEndian(b + 12, 4));
    entrySize = uint32_t(ReadBigEndian(b + 16, 4));
    entryCount = uint32_t(ReadBigEndian(b + 20, 4));
    blockSize = uint32_t(ReadBigEndian(b + 24, 4));
    flags = uint32_t(ReadBigEndian(b + 28, 4));
}

// @func 0x0060D3FC fios::psarc::ArchiveLayout::ArchiveLayout
ArchiveLayout::ArchiveLayout(const Header& header, const uint8_t* extended) : m_header(header)
{
    if (header.major > 2 && extended) {
        m_tocOffset = ReadBigEndian(extended, 8);
        m_tocSize = ReadBigEndian(extended + 8, 8);
    } else {
        // Older archives: the TOC length counts the 32-byte header in front of it.
        m_header.tocLength = header.tocLength > Header::kSize ? header.tocLength - uint32_t(Header::kSize) : 0;
        m_tocOffset = Header::kSize;
        m_tocSize = m_header.tocLength;
    }
    if (header.blockSize <= 0x100)
        m_blockSizeBytes = 1;
    else if (header.blockSize <= 0x10000)
        m_blockSizeBytes = 2;
    else if (header.blockSize <= 0x1000000)
        m_blockSizeBytes = 3;
    else
        m_blockSizeBytes = 4;
    m_sorted = (header.flags & kFlagTocSorted) != 0;
}

// @func 0x0060D398 fios::psarc::ArchiveLayout::~ArchiveLayout
// @func 0x0060D368 fios::psarc::ArchiveLayout::~ArchiveLayout (deleting)
ArchiveLayout::~ArchiveLayout() = default;

// @func 0x0060D3A4 fios::psarc::ArchiveLayout::SortToc
void ArchiveLayout::SortToc(uint8_t* entries)
{
    if (!(m_header.flags & kFlagTocSorted))
        std::qsort(entries, m_header.entryCount, m_header.entrySize, CompareDigests);
    m_sorted = true;
}

// @func 0x0060C830 fios::psarc::Header::IsValid
bool Header::IsValid() const
{
    const bool knownVersion = major == 1 || major == 3;
    const bool tocHoldsEntries = tocLength != 0 && uint64_t(tocLength) >= uint64_t(entrySize) * entryCount;
    return std::memcmp(magic, "PSAR", 4) == 0 && knownVersion && tocHoldsEntries && entrySize >= 30 &&
           blockSize > 0xFF;
}

bool Header::IsCompressed() const
{
    static const uint8_t kNone[4] = {};
    return std::memcmp(compression, kNone, 4) != 0;
}

// @func 0x0060C800 fios::psarc::TocEntry::FirstBlock
int32_t TocEntryView::FirstBlock() const
{
    return int32_t(ReadBigEndian(bytes + 16, 4));
}

// @func 0x0060C8E4 fios::psarc::TocEntry::UncompressedSize
uint64_t TocEntryView::UncompressedSize() const
{
    return ReadBigEndian(bytes + 20, 5);
}

// @func 0x0060C914 fios::psarc::TocEntry::FileOffset
uint64_t TocEntryView::FileOffset() const
{
    return ReadBigEndian(bytes + 25, 5);
}

// @func 0x0060C944 fios::psarc::IsEntryStored
bool IsEntryStored(const Header& header, const TocEntryView& entry)
{
    return !header.IsCompressed() || entry.FirstBlock() == -1;
}

// @func 0x0060D01C fios::psarc::CompareDigests
int CompareDigests(const void* a, const void* b)
{
    return std::memcmp(a, b, 16);
}

// @func 0x0060CE54 fios::psarc::FindEntryByDigest
TocEntryView TocView::FindByDigest(const uint8_t digest[16]) const
{
    if (!entries)
        return {};
    if (sortedByDigest) {
        // Each entry starts with its digest, so the digest is the bsearch key.
        uint8_t key[16];
        std::memcpy(key, digest, 16);
        const void* hit = std::bsearch(key, entries, entryCount, entrySize, CompareDigests);
        return { static_cast<const uint8_t*>(hit) };
    }
    for (uint32_t i = 0; i < entryCount; ++i) {
        TocEntryView e = Entry(i);
        if (std::memcmp(e.Digest(), digest, 16) == 0)
            return e;
    }
    return {};
}

// @func 0x0060CFE8 fios::psarc::FindManifestEntry
TocEntryView TocView::FindManifest() const
{
    const uint8_t zero[16] = {};
    return FindByDigest(zero);
}

// @func 0x0060D048 fios::psarc::FindEntryByPath
TocEntryView TocView::FindByPath(const char* path) const
{
    const Md5Digest digest = Md5Path(path, ignoreCase);
    return FindByDigest(digest.bytes);
}

// @func 0x0060C9B4 fios::psarc::LocateBlock
bool LocateBlock(const BlockTableView& table, const TocEntryView& entry, uint32_t blockIndex,
                 BlockLocation& out)
{
    const int32_t first = entry.FirstBlock();
    if (first == -1) {
        // No slots in the size table: the entry is stored contiguously.
        out.compressed = false;
        out.storedSize = table.blockSize;
        out.fileOffset = entry.FileOffset() + uint64_t(blockIndex) * table.blockSize;
        return true;
    }

    const uint64_t size = entry.UncompressedSize();
    const uint64_t firstBlock = uint32_t(first);
    const uint64_t lastBlock = firstBlock + (size ? (size - 1) / table.blockSize : 0);
    const uint64_t target = firstBlock + blockIndex;
    // A slot value of 0 means a full block of 2^(8*sizeBytes) bytes.
    const uint64_t fullBlock = uint64_t(1) << (table.sizeBytes * 8);
    auto slotSize = [&](uint64_t block) {
        const uint64_t v = ReadBigEndian(table.SizeSlot(uint32_t(block)), table.sizeBytes);
        return v ? v : fullBlock;
    };

    // Start from the nearest checkpoint inside the entry, else the entry start.
    const uint32_t stride = BlockTableView::kCheckpointStride;
    uint64_t checkpoint = ((target + stride / 2) / stride) * stride;
    while (checkpoint > lastBlock)
        checkpoint -= stride;
    uint64_t block = firstBlock;
    uint64_t offset = entry.FileOffset();
    if (table.checkpoints && firstBlock < checkpoint) {
        block = checkpoint;
        offset = ReadBigEndian(table.checkpoints + (checkpoint / stride) * 5, 5);
    }

    for (; block < target; ++block)
        offset += slotSize(block);
    while (block > target)
        offset -= slotSize(--block);

    const uint64_t stored = ReadBigEndian(table.SizeSlot(uint32_t(target)), table.sizeBytes);
    if (stored == 0) {
        out.compressed = false;
        out.storedSize = fullBlock;
    } else {
        // The short tail block may be stored raw: its stored size equals the
        // remaining uncompressed bytes.
        out.compressed = !(target == lastBlock && size % table.blockSize == stored);
        out.storedSize = stored;
    }
    out.fileOffset = offset;
    return true;
}

// Every entry is walked once from its file offset, adding up the stored block sizes; blocks
// of entries that fit one block are reached without the index.
// @func 0x0060D0A8 fios::psarc::BuildCheckpoints
void BuildCheckpoints(const BlockTableView& table, std::vector<uint8_t>& checkpoints)
{
    const uint8_t* slots = table.toc + size_t(table.entrySize) * table.entryCount;
    const uint64_t slotCount = table.slotCount;
    const uint64_t fullBlock = uint64_t(1) << (table.sizeBytes * 8);
    checkpoints.assign(size_t((slotCount + BlockTableView::kCheckpointStride - 1) / BlockTableView::kCheckpointStride) * 5, 0);
    for (uint32_t i = 0; i < table.entryCount; ++i) {
        const TocEntryView entry{ table.toc + size_t(i) * table.entrySize };
        const uint64_t size = entry.UncompressedSize();
        const int32_t first = entry.FirstBlock();
        if (size == 0 || first == -1)
            continue;
        const uint64_t begin = uint32_t(first);
        const uint64_t end = std::min<uint64_t>(slotCount, begin + (size - 1) / table.blockSize + 1);
        uint64_t offset = entry.FileOffset();
        for (uint64_t block = begin; block < end; ++block) {
            if (block % BlockTableView::kCheckpointStride == 0) {
                uint8_t* out = &checkpoints[size_t(block / BlockTableView::kCheckpointStride) * 5];
                for (int byte = 0; byte < 5; ++byte)
                    out[byte] = uint8_t(offset >> (32 - 8 * byte));
            }
            const uint64_t stored = ReadBigEndian(slots + block * table.sizeBytes, table.sizeBytes);
            offset += stored ? stored : fullBlock;
        }
    }
}

// @func 0x0060CCD4 fios::psarc::IsRangeStored
bool IsRangeStored(const BlockTableView& table, const TocEntryView& entry, uint64_t offset,
                   uint64_t length)
{
    const uint64_t size = entry.UncompressedSize();
    const uint64_t end = offset + length;
    if (size < offset || size < end)
        return false;
    if (!table.compressed || entry.FirstBlock() == -1)
        return true;

    const uint64_t firstBlock = offset / table.blockSize;
    const uint64_t lastBlock = end / table.blockSize - (end % table.blockSize == 0 ? 1 : 0);
    for (uint64_t block = firstBlock; block <= lastBlock && lastBlock >= firstBlock; ++block) {
        BlockLocation where;
        if (!LocateBlock(table, entry, uint32_t(block), where) || where.compressed)
            return false;
    }
    return true;
}

} // namespace psarc

std::unique_ptr<FileStream> MakeHostStream(std::unique_ptr<plat::File> file, const char* path)
{
    if (!file)
        return nullptr;
    return std::make_unique<HostStream>(std::move(file), path);
}

std::string NormalizeArchivePath(const char* gamePath)
{
    std::string p = plat::StripDataRoot(gamePath ? gamePath : "");
    for (char& c : p)
        if (c >= 'A' && c <= 'Z')
            c = (char)(c - 'A' + 'a');
    static const char* const kMounts[] = { "/app_home/", "/dev_bdvd/ps3_game/usrdir/", "/dev_hdd0/game/" };
    for (const char* m : kMounts) {
        size_t n = std::strlen(m);
        if (p.compare(0, n, m) == 0) {
            p.erase(0, n);
            break;
        }
    }
    while (!p.empty() && p.front() == '/')
        p.erase(0, 1);
    // Some sounds are named "Audio//Stream/...": repeated slashes count as one.
    for (size_t at; (at = p.find("//")) != std::string::npos;)
        p.erase(at, 1);
    while (p.compare(0, 2, "./") == 0)
        p.erase(0, 2);
    return p;
}

// ---------------------------------------------------------------------------
// Entry stream: decodes blocks on demand, caching the last one.
// ---------------------------------------------------------------------------
class PsarcEntryStream final : public FileStream {
public:
    PsarcEntryStream(PsarcArchive& archive, int index) : m_archive(archive), m_entry(archive.m_entries[index])
    {
        m_path = m_entry.name;
    }

    size_t ReadAt(uint64_t offset, void* dst, size_t bytes) override
    {
        // Stored data needs no decoding: one read from the archive file.
        if (offset < m_entry.size) {
            const size_t want = size_t(std::min<uint64_t>(bytes, m_entry.size - offset));
            if (m_archive.EntryStoredUpTo(m_entry, offset + want))
                return m_archive.ReadStoredRange(m_entry, offset, dst, want) ? want : 0;
        }
        uint8_t* out = static_cast<uint8_t*>(dst);
        size_t done = 0;
        const uint64_t blockSize = m_archive.m_blockSize;
        while (done < bytes && offset < m_entry.size) {
            const uint32_t block = (uint32_t)(offset / blockSize);
            if (!LoadBlock(block))
                break;
            const size_t inBlock = (size_t)(offset - (uint64_t)block * blockSize);
            const size_t n = std::min(bytes - done, m_cache.size() - inBlock);
            std::memcpy(out + done, m_cache.data() + inBlock, n);
            done += n;
            offset += n;
        }
        return done;
    }
    size_t WriteAt(uint64_t, const void*, size_t) override { return 0; } // archives are read-only
    uint64_t Size() const override { return m_entry.size; }
    bool Ok() const override { return !m_failed; }

private:
    bool LoadBlock(uint32_t block)
    {
        if (m_cachedBlock == (int64_t)block)
            return true;
        const uint64_t blockSize = m_archive.m_blockSize;
        const uint64_t start = (uint64_t)block * blockSize;
        const size_t length = (size_t)std::min<uint64_t>(blockSize, m_entry.size - start);
        m_cache.resize(length);
        if (!m_archive.DecodeBlock(m_entry, block, m_cache.data(), length)) {
            m_failed = true;
            m_cachedBlock = -1;
            return false;
        }
        m_cachedBlock = block;
        return true;
    }

    PsarcArchive& m_archive;
    const PsarcArchive::Entry& m_entry;
    std::vector<uint8_t> m_cache;
    int64_t m_cachedBlock = -1;
    bool m_failed = false;
};

// ---------------------------------------------------------------------------
// Shared block buffers
// ---------------------------------------------------------------------------
namespace psarc {

BlockBufferPool& BlockBufferPool::Get()
{
    // Never destroyed: archives still mounted at exit give their buffers back after the
    // static objects of this file are gone.
    static BlockBufferPool* s_pool = new BlockBufferPool;
    return *s_pool;
}

// @func 0x005EF07C fios::dearchiver::allocateBlockBuffer
bool BlockBufferPool::AllocateBuffer(Slot& slot, size_t size)
{
    try {
        slot.buffer.assign(size, 0);
    } catch (const std::bad_alloc&) {
        fios::platform::Log("fios dearchiver: allocator did not return a buffer\n");
        slot.buffer.clear();
        return false;
    }
    return true;
}

// @func 0x005EFC8C fios::dearchiver::findBlockBuffer
// Lock held. A buffer still being filled is waited for.
int BlockBufferPool::FindLocked(const Key& key, std::unique_lock<std::mutex>& guard)
{
    for (;;) {
        int match = -1;
        for (int i = 0; i < kSlots; ++i) {
            if (m_slots[i].keyValid && m_slots[i].key == key && !m_slots[i].buffer.empty()) {
                match = i;
                break;
            }
        }
        if (match < 0)
            return -1;
        if (m_slots[match].fillers == 0) {
            ++m_slots[match].readers;
            return match;
        }
        m_changed.wait(guard);
    }
}

// @func 0x005F097C fios::dearchiver::lookupBlockBuffer
int BlockBufferPool::Find(const Key& key)
{
    std::unique_lock<std::mutex> guard(m_lock);
    return FindLocked(key, guard);
}

// @func 0x005F0718 fios::dearchiver::acquireBlockBuffer
int BlockBufferPool::Acquire(const Key& key, size_t size, bool lookupFirst, bool* found)
{
    std::unique_lock<std::mutex> guard(m_lock);
    if (found)
        *found = false;
    for (;;) {
        if (lookupFirst) {
            const int existing = FindLocked(key, guard);
            if (existing >= 0) {
                if (found)
                    *found = true;
                return existing;
            }
        }
        int busy = 0, idle = -1;
        for (int i = 0; i < kSlots; ++i) {
            if (m_slots[i].readers + m_slots[i].fillers > 0)
                ++busy;
            else if (idle < 0)
                idle = i;
        }
        // Decoded blocks leave one buffer for the raw read they may need.
        if (idle >= 0 && (key.compressed || busy < kSlots - 1)) {
            Slot& slot = m_slots[idle];
            if (slot.buffer.size() < size && !AllocateBuffer(slot, size))
                return -1;
            slot.key = key;
            slot.keyValid = true;
            slot.length = 0;
            slot.readers = 0;
            slot.fillers = 1;
            return idle;
        }
        m_changed.wait(guard);
    }
}

// @func 0x005F061C fios::dearchiver::publishBlockBuffer
void BlockBufferPool::Publish(int slot)
{
    if (slot < 0)
        return;
    std::lock_guard<std::mutex> guard(m_lock);
    m_slots[slot].readers = 1;
    m_slots[slot].fillers = 0;
    m_changed.notify_all();
}

// @func 0x005F0460 fios::dearchiver::releaseBlockBuffer
void BlockBufferPool::Release(int slot, bool keep)
{
    if (slot < 0)
        return;
    std::lock_guard<std::mutex> guard(m_lock);
    Slot& s = m_slots[slot];
    if (s.fillers > 0)
        --s.fillers;
    else if (s.readers > 0)
        --s.readers;
    if (!keep)
        s.keyValid = false;
    m_changed.notify_all();
}

// @func 0x005F05A0 fios::dearchiver::releaseBlockBufferPair
void BlockBufferPool::ReleasePair(int (&slots)[2], bool keep)
{
    Release(slots[0], keep);
    slots[0] = -1;
    Release(slots[1], keep);
    slots[1] = -1;
}

// @func 0x005F038C fios::dearchiver::invalidateBlockBuffers
void BlockBufferPool::Invalidate(const void* archive)
{
    std::lock_guard<std::mutex> guard(m_lock);
    for (Slot& slot : m_slots) {
        if (slot.key.archive == archive)
            slot.keyValid = false;
    }
}

// @func 0x005F0A2C fios::dearchiver::freeBlockBuffers
void BlockBufferPool::FreeAll()
{
    std::lock_guard<std::mutex> guard(m_lock);
    for (Slot& slot : m_slots) {
        if (slot.readers + slot.fillers > 0)
            continue;   // still in use: freed when the pool is next emptied
        slot.buffer.clear();
        slot.buffer.shrink_to_fit();
        slot.keyValid = false;
    }
}

} // namespace psarc

// ---------------------------------------------------------------------------
// Archive
// ---------------------------------------------------------------------------
PsarcArchive::~PsarcArchive()
{
    psarc::BlockBufferPool::Get().Invalidate(this);
}

std::unique_ptr<PsarcArchive> PsarcArchive::Open(std::unique_ptr<plat::File> file, const char* path,
                                                 std::string* problem)
{
    if (!file)
        return nullptr;
    std::unique_ptr<PsarcArchive> archive(new PsarcArchive());
    archive->m_file = std::move(file);
    archive->m_path = path ? path : "";
    if (!archive->ReadToc() || !archive->ReadManifest()) {
        if (problem)
            *problem = archive->m_problem.empty() ? "its list of files is damaged" : archive->m_problem;
        return nullptr;
    }
    return archive;
}

uint64_t PsarcArchive::FileSize() const { return uint64_t(m_file->Size()); }

uint64_t PsarcArchive::RequiredSize() const
{
    uint64_t required = 0;
    for (const Entry& entry : m_entries) {
        if (entry.size == 0)
            continue;
        const bool stored = !m_compressed || entry.firstBlock == kNoBlocks;
        const uint64_t lastBlock = (entry.size - 1) / m_blockSize;
        psarc::BlockLocation last;
        if (stored)
            required = std::max(required, entry.offset + entry.size);
        else if (entry.firstBlock + lastBlock < m_blockCount &&
                 psarc::LocateBlock(m_table, entry.toc, uint32_t(lastBlock), last))
            required = std::max(required, last.fileOffset + last.storedSize);
    }
    return required;
}

// A block is stored as is when its size slot is 0 (a full block kept
// uncompressed). The data of an entry's blocks is contiguous, so a prefix of
// stored blocks maps 1:1 onto the file.
bool PsarcArchive::EntryStoredUpTo(const Entry& entry, uint64_t end) const
{
    if (m_blockSize == 0 || end == 0)
        return end == 0;
    if (!m_compressed || entry.firstBlock == kNoBlocks)
        return true;   // no slots in the size table: one contiguous piece
    const uint64_t blocks = (std::min(end, entry.size) + m_blockSize - 1) / m_blockSize;
    if (entry.firstBlock + blocks > m_blockCount)
        return false;
    return psarc::IsRangeStored(m_table, entry.toc, 0, std::min(end, entry.size));
}

bool PsarcArchive::IsStoredUpTo(int index, uint64_t end) const
{
    return index >= 0 && size_t(index) < m_entries.size() && EntryStoredUpTo(m_entries[size_t(index)], end);
}

// @func 0x005F19D8 fios::dearchiver::readStoredRange
// Callers check EntryStoredUpTo first.
bool PsarcArchive::ReadStoredRange(const Entry& entry, uint64_t offset, void* dst, size_t bytes)
{
    if (fios::trace::IsEnabled())
        fios::trace::PsarcUncompressedRead(-1, entry.offset + offset, bytes, m_path.c_str());
    return ReadRaw(entry.offset + offset, dst, bytes);
}

bool PsarcArchive::ReadStored(int index, uint64_t offset, void* dst, size_t bytes)
{
    if (index < 0 || size_t(index) >= m_entries.size())
        return false;
    const Entry& entry = m_entries[size_t(index)];
    if (offset + bytes > entry.size || !EntryStoredUpTo(entry, offset + bytes))
        return false;
    return ReadStoredRange(entry, offset, dst, bytes);
}

bool PsarcArchive::FileRange(int index, uint64_t offset, uint64_t length, uint64_t* begin, uint64_t* end) const
{
    if (index < 0 || size_t(index) >= m_entries.size())
        return false;
    const Entry& entry = m_entries[size_t(index)];
    if (offset >= entry.size || length == 0)
        return false;
    length = std::min(length, entry.size - offset);
    const uint64_t firstBlock = offset / m_blockSize, lastBlock = (offset + length - 1) / m_blockSize;
    if (entry.firstBlock != kNoBlocks && entry.firstBlock + lastBlock >= m_blockCount)
        return false;
    psarc::BlockLocation first, last;
    if (!psarc::LocateBlock(m_table, entry.toc, uint32_t(firstBlock), first) ||
        !psarc::LocateBlock(m_table, entry.toc, uint32_t(lastBlock), last))
        return false;
    // A stored block starts and ends where the bytes do.
    *begin = first.fileOffset + (first.compressed ? 0 : offset % m_blockSize);
    *end = last.compressed ? last.fileOffset + last.storedSize
                           : last.fileOffset + (offset + length - 1) % m_blockSize + 1;
    return true;
}

bool PsarcArchive::ReadRaw(uint64_t offset, void* dst, size_t bytes)
{
    std::lock_guard<std::mutex> lock(m_fileLock);
    return m_file->Seek((int64_t)offset, SEEK_SET) && m_file->Read(dst, bytes) == bytes;
}

// @func 0x005F16F4 fios::dearchiver::loadArchiveTOC
// Header check, then the entry table and the block size table.
bool PsarcArchive::ReadToc()
{
    uint8_t bytes[psarc::Header::kSize];
    psarc::Header header;
    auto fail = [this](const char* why) {
        plat::Log(plat::LogLevel::Error, "%s: %s\n", m_path.c_str(), why);
        m_problem = why;
        return false;
    };
    if (!ReadRaw(0, bytes, sizeof(bytes)))
        return fail("too short for a PSARC archive");
    header.Decode(bytes);
    if (std::memcmp(bytes, "NPD", 4) == 0 || std::memcmp(bytes, "SCE", 4) == 0)
        return fail("the archive is encrypted; decrypt it first");
    if (std::memcmp(header.magic, "PSAR", 4) != 0)
        return fail("not a PSARC archive");
    if (!header.IsValid())
        return fail("damaged PSARC header");
    if (header.major != 1)
        return fail("unsupported PSARC version (only 1.x is)");
    m_compressed = header.IsCompressed();
    if (m_compressed && std::memcmp(header.compression, "zlib", 4) != 0) {
        plat::Log(plat::LogLevel::Error, "%s: unsupported compression '%.4s'\n", m_path.c_str(),
                  (const char*)header.compression);
        return false;
    }
    const uint32_t tocLength = header.tocLength;
    const uint32_t entrySize = header.entrySize;
    const uint32_t entryCount = header.entryCount;
    m_blockSize = header.blockSize;
    m_flags = header.flags;
    if (entryCount == 0 || tocLength < 32 || (uint64_t)entrySize * entryCount > tocLength - 32 ||
        tocLength > (uint64_t)m_file->Size())
        return fail("damaged PSARC table of contents");

    std::vector<uint8_t>& toc = m_toc;
    try {
        toc.resize(tocLength - 32);
    } catch (const std::bad_alloc&) {
        fios::platform::Log("Allocation of %lu bytes for archive TOC failed!\n", (unsigned long)(tocLength - 32));
        return false;
    }
    if (!ReadRaw(32, toc.data(), toc.size())) {
        fios::platform::Log("Reading TOC of '%s' failed! err = %d\n", m_path.c_str(), int(fios::kError_EOF));
        return false;
    }

    // NOTE: the port keeps the TOC in file order (manifest line i names entry i + 1), so
    // it is not sorted by digest here (ArchiveLayout::SortToc).
    const psarc::ArchiveLayout layout(header, nullptr);
    const uint64_t fileSize = (uint64_t)m_file->Size();
    m_entries.resize(entryCount);
    unsigned truncated = 0;
    for (uint32_t i = 0; i < entryCount; ++i) {
        const psarc::TocEntryView e{ toc.data() + (size_t)i * entrySize };
        Entry& entry = m_entries[i];
        entry.toc = e;
        entry.firstBlock = (uint32_t)e.FirstBlock();
        entry.size = e.UncompressedSize();
        entry.offset = e.FileOffset();
        truncated += entry.size != 0 && entry.offset >= fileSize;
    }
    if (truncated)
        plat::Log(plat::LogLevel::Error, "%s: %u of its %u files lie past the end of the archive; is the copy complete?\n",
                  m_path.c_str(), truncated, entryCount);

    const int width = layout.BlockSizeBytes();
    m_blockCount = (toc.size() - (size_t)entrySize * entryCount) / size_t(width);
    m_table.toc = toc.data();
    m_table.entrySize = entrySize;
    m_table.entryCount = entryCount;
    m_table.blockSize = m_blockSize;
    m_table.sizeBytes = uint8_t(width);
    m_table.slotCount = m_blockCount;
    m_table.compressed = m_compressed;
    if (m_compressed) {
        psarc::BuildCheckpoints(m_table, m_checkpoints);
        m_table.checkpoints = m_checkpoints.data();
    }
    return true;
}

// @func 0x005F1B54 fios::dearchiver::readArchiveBlock
// A block another stream decoded recently is copied from the shared
// buffers; otherwise it is decoded into one (stored blocks are read as they
// are, compressed ones inflated) and shared.
bool PsarcArchive::DecodeBlock(const Entry& entry, uint32_t block, uint8_t* dst, size_t length)
{
    psarc::BlockBufferPool& pool = psarc::BlockBufferPool::Get();
    const psarc::BlockBufferPool::Key key{ this, uint64_t(entry.firstBlock) + block, false };
    bool found = false;
    const int slot = pool.Acquire(key, length, true, &found);
    if (slot < 0)
        return DecodeBlockDirect(entry, block, dst, length);
    if (found) {
        const bool ok = pool.Length(slot) == length;
        if (ok)
            std::memcpy(dst, pool.Data(slot), length);
        if (ok && fios::trace::IsEnabled())
            fios::trace::PsarcDecompressedCacheHit(-1, key.block * m_blockSize, length, m_path.c_str());
        pool.Release(slot, ok);
        return ok || DecodeBlockDirect(entry, block, dst, length);
    }
    const bool ok = DecodeBlockDirect(entry, block, pool.Data(slot), length);
    if (ok) {
        pool.Length(slot) = length;
        std::memcpy(dst, pool.Data(slot), length);
    }
    pool.Publish(slot);
    pool.Release(slot, ok);
    return ok;
}

bool PsarcArchive::DecodeBlockDirect(const Entry& entry, uint32_t block, uint8_t* dst, size_t length)
{
    if (!m_compressed || entry.firstBlock == kNoBlocks)
        return ReadRaw(entry.offset + (uint64_t)block * m_blockSize, dst, length);
    const size_t index = (size_t)entry.firstBlock + block;
    psarc::BlockLocation where;
    if (index >= m_blockCount || !psarc::LocateBlock(m_table, entry.toc, block, where)) {
        plat::Log(plat::LogLevel::Error, "%s: '%s' has no block %u in the block table\n", m_path.c_str(),
                  entry.name.c_str(), (unsigned)block);
        return false;
    }
    const uint64_t offset = where.fileOffset;
    const uint32_t stored = uint32_t(where.storedSize);
    if (stored == length && !where.compressed && stored == m_blockSize) {
        if (fios::trace::IsEnabled())
            fios::trace::PsarcUncompressedRead(-1, offset, length, m_path.c_str());
        return ReadRaw(offset, dst, length);
    }

    // The raw bytes go through a shared buffer too, so a block decoded twice
    // is only read once.
    psarc::BlockBufferPool& pool = psarc::BlockBufferPool::Get();
    bool rawCached = false;
    const int rawSlot = pool.Acquire({ this, index, true }, stored, true, &rawCached);
    std::vector<uint8_t> raw(stored);
    if (rawSlot >= 0 && rawCached) {
        std::memcpy(raw.data(), pool.Data(rawSlot), stored);
        pool.Release(rawSlot, true);
        if (fios::trace::IsEnabled())
            fios::trace::PsarcCompressedCacheHit(-1, offset, stored, m_path.c_str());
    } else {
        if (fios::trace::IsEnabled())
            fios::trace::PsarcCompressedRead(-1, offset, stored, m_path.c_str());
        const bool ok = ReadRaw(offset, raw.data(), raw.size());
        if (rawSlot >= 0) {
            if (ok)
                std::memcpy(pool.Data(rawSlot), raw.data(), stored);
            pool.Publish(rawSlot);
            pool.Release(rawSlot, ok);
        }
        if (!ok)
            return false;
    }
    if (fios::trace::IsEnabled())
        fios::trace::PsarcDecompressStart(-1, offset, stored, m_path.c_str());
    struct DecompressTrace {
        const std::string& path;
        ~DecompressTrace()
        {
            if (fios::trace::IsEnabled())
                fios::trace::PsarcDecompressEnd(-1, path.c_str());
        }
    } decompressTrace{ m_path };
    // A block that did not shrink is kept uncompressed. Compressed blocks are
    // zlib streams (0x78 header byte).
    if (stored == length && !(raw.size() >= 2 && raw[0] == 0x78 && ((raw[0] << 8) | raw[1]) % 31 == 0)) {
        std::memcpy(dst, raw.data(), length);
        return true;
    }
    // Like the console's dearchiver, hand the block to the FIOS decompressor once the
    // file system is up; inflate directly before that.
    size_t n = SIZE_MAX;
    if (fios::EdgeZlibDecompressor* decompressor = fios::ArchiveDecompressor()) {
        fios::DecompressRequest request;
        request.src = raw.data();
        request.srcSize = (uint32_t)raw.size();
        request.dst = dst;
        request.dstSize = (uint32_t)length;
        const int32_t produced = decompressor->Decompress(request);
        if (produced >= 0)
            n = (size_t)produced;
    }
    if (n != length)
        n = Inflater::InflateBuffer(raw.data(), raw.size(), dst, length, true);
    if (n == length)
        return true;
    if (stored == length) { // header lookalike that was really stored data
        std::memcpy(dst, raw.data(), length);
        return true;
    }
    plat::Log(plat::LogLevel::Error, "%s: corrupt block %u\n", m_path.c_str(), (unsigned)index);
    return false;
}

std::vector<uint8_t> PsarcArchive::ReadWholeEntry(const Entry& entry)
{
    std::vector<uint8_t> data((size_t)entry.size);
    size_t done = 0;
    uint32_t block = 0;
    while (done < data.size()) {
        const size_t length = std::min<size_t>(m_blockSize, data.size() - done);
        if (!DecodeBlock(entry, block, data.data() + done, length))
            return {};
        done += length;
        ++block;
    }
    return data;
}

// @func 0x005F2B7C fios::dearchiver::loadArchiveManifest
// Entry 0 lists the entry paths; each is matched to its entry by digest.
bool PsarcArchive::ReadManifest()
{
    // The manifest cannot decode to more than its blocks hold.
    const uint64_t limit = m_compressed ? (uint64_t)m_blockCount * m_blockSize : (uint64_t)m_file->Size();
    std::vector<uint8_t> manifest;
    if (m_entries[0].size <= limit)
        manifest = ReadWholeEntry(m_entries[0]);
    if (manifest.empty() && m_entries[0].size != 0) {
        fios::platform::Log("Reading manifest of '%s' failed! err = %d\n", m_path.c_str(),
                            int(fios::kError_Decompression));
        return false;
    }
    m_entries[0].name = "<manifest>";

    std::vector<std::string> names;
    size_t start = 0;
    for (size_t i = 0; i <= manifest.size(); ++i) {
        if (i == manifest.size() || manifest[i] == '\n' || manifest[i] == '\0') {
            if (i > start) {
                std::string name((const char*)manifest.data() + start, i - start);
                if (!name.empty() && name.back() == '\r')
                    name.pop_back();
                names.push_back(std::move(name));
            }
            start = i + 1;
        }
    }

    // Names are listed in table order; the MD5 of each name (upper-cased when
    // the archive ignores case) identifies its entry, which lets us cope with
    // archives whose table was sorted by hash.
    std::unordered_map<std::string, int> byHash;
    for (size_t i = 1; i < m_entries.size(); ++i)
        byHash.emplace(std::string((const char*)m_entries[i].toc.Digest(), 16), (int)i);

    for (size_t n = 0; n < names.size(); ++n) {
        const Md5Digest digest = Md5Path(names[n].c_str(), (m_flags & kFlag_IgnoreCase) != 0);
        int index = (int)n + 1;
        auto it = byHash.find(std::string((const char*)digest.bytes, 16));
        if (it != byHash.end())
            index = it->second;
        if (index >= (int)m_entries.size())
            continue;
        m_entries[index].name = names[n];
        m_byName.emplace(NormalizeArchivePath(names[n].c_str()), index);
    }
    plat::Log(plat::LogLevel::Info, "Mounted %s (%u files)\n", m_path.c_str(),
              (unsigned)m_byName.size());
    return true;
}

int PsarcArchive::Find(const char* gamePath) const
{
    auto it = m_byName.find(NormalizeArchivePath(gamePath));
    return it == m_byName.end() ? -1 : it->second;
}

uint64_t PsarcArchive::EntrySize(int index) const
{
    return index > 0 && index < (int)m_entries.size() ? m_entries[size_t(index)].size : 0;
}

std::vector<uint8_t> PsarcArchive::ReadEntry(int index)
{
    return index > 0 && index < (int)m_entries.size() ? ReadWholeEntry(m_entries[size_t(index)]) : std::vector<uint8_t>();
}

bool PsarcArchive::GetStoredEntry(int index, StoredEntry& out) const
{
    if (index <= 0 || index >= (int)m_entries.size())
        return false;
    const Entry& entry = m_entries[size_t(index)];
    out = StoredEntry{};
    out.name = entry.name;
    std::memcpy(out.digest, entry.toc.Digest(), sizeof(out.digest));
    out.size = entry.size;
    out.offset = entry.offset;
    out.hasBlocks = m_compressed && entry.firstBlock != kNoBlocks;
    if (!out.hasBlocks) {
        out.storedSize = entry.size;
        return true;
    }
    const uint64_t blocks = (entry.size + m_blockSize - 1) / m_blockSize;
    if (entry.firstBlock + blocks > m_blockCount)
        return false;
    for (uint64_t i = 0; i < blocks; ++i) {
        const uint32_t slot = uint32_t(psarc::ReadBigEndian(m_table.SizeSlot(entry.firstBlock + uint32_t(i)), m_table.sizeBytes));
        out.blockSizes.push_back(slot);
        out.storedSize += slot ? slot : m_blockSize;
    }
    return true;
}

std::vector<std::pair<std::string, int>> PsarcArchive::NamedEntries() const
{
    return { m_byName.begin(), m_byName.end() };
}

std::unique_ptr<FileStream> PsarcArchive::OpenEntry(int index)
{
    if (index <= 0 || index >= (int)m_entries.size())
        return nullptr;
    return std::make_unique<PsarcEntryStream>(*this, index);
}

} // namespace ape::file

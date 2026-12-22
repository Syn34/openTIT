// openTIT - PlayStation archive (.psarc) reader.
//
// On PS3 FIOS mounts Sly4.psarc itself; this is the PC replacement used by
// the asynchronous file device. Format (all integers big-endian):
//
//   header   "PSAR", u16 major, u16 minor, char compression[4] ("zlib"),
//            u32 tocLength (header + toc + block table), u32 tocEntrySize,
//            u32 entryCount, u32 blockSize, u32 archiveFlags
//   toc      entryCount x { u8 md5[16], u32 firstBlock, u40 size, u40 offset }
//   blocks   compressed size of every block, in as many bytes as needed to
//            hold blockSize - 1 (0 = a full, stored block)
//
// Entry 0 is the manifest: the newline separated names of entries 1..n.
// Each block is either stored or an independent zlib stream.
#pragma once

#include "ape/file/FileStream.h"

#include <cstdint>
#include <memory>
#include <condition_variable>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace plat { class File; }

namespace ape::file {

// Table-of-contents primitives shared with FIOS's PSARC dearchiver.
namespace psarc {

// Big-endian unsigned integer of `bytes` bytes (up to 8).
uint64_t ReadBigEndian(const uint8_t* p, int bytes);

// The fixed archive header, decoded.
struct Header {
    uint8_t magic[4] = {};         // "PSAR"
    uint16_t major = 0;
    uint16_t minor = 0;
    uint8_t compression[4] = {};   // "zlib"; all zero = nothing compressed
    uint32_t tocLength = 0;
    uint32_t entrySize = 0;
    uint32_t entryCount = 0;
    uint32_t blockSize = 0;
    uint32_t flags = 0;

    static constexpr size_t kSize = 32;
    void Decode(const uint8_t* bytes);
    // Sanity check before the TOC is trusted: magic, version, an entry size
    // big enough for the fields, a TOC that holds the entries, and blocks of
    // more than 255 bytes.
    bool IsValid() const;
    bool IsCompressed() const;
};

// What the dearchiver derives from an archive header when it mounts the archive (FIOS
// class with vtable 0x00F17820): where the TOC lies, how wide the block-size slots are and
// whether the TOC is sorted by digest.
class ArchiveLayout {
public:
    // `extended` holds the 64-bit TOC offset and size that follow the header of archives
    // newer than version 2 (ignored for older ones, whose TOC directly follows the header).
    ArchiveLayout(const Header& header, const uint8_t* extended);
    virtual ~ArchiveLayout();

    const Header& ArchiveHeader() const { return m_header; }
    uint64_t TocOffset() const { return m_tocOffset; }
    uint64_t TocSize() const { return m_tocSize; }
    // Bytes of one block-size slot: enough for the block size (1..4).
    int BlockSizeBytes() const { return m_blockSizeBytes; }
    bool IsSorted() const { return m_sorted; }
    // Sorts the loaded TOC `entries` by digest unless the archive says it already is.
    void SortToc(uint8_t* entries);

private:
    Header m_header;
    uint64_t m_tocOffset = 0;
    uint64_t m_tocSize = 0;
    uint8_t m_blockSizeBytes = 4;
    bool m_sorted = false;
};
constexpr uint32_t kFlagTocSorted = 4;  // archive flag: TOC stored sorted by digest

// One raw TOC entry: md5[16], u32 firstBlock, u40 size, u40 offset.
struct TocEntryView {
    const uint8_t* bytes = nullptr;
    const uint8_t* Digest() const { return bytes; }
    // -1 (all ones) = the entry has no blocks in the block-size table.
    int32_t FirstBlock() const;
    uint64_t UncompressedSize() const;
    uint64_t FileOffset() const;
};

// Whether the data of `entry` is stored as is (archive not compressed, or an
// entry without block-size table slots).
bool IsEntryStored(const Header& header, const TocEntryView& entry);

// The TOC as loaded, for lookups by digest.
struct TocView {
    const uint8_t* entries = nullptr;
    uint32_t entrySize = 0;
    uint32_t entryCount = 0;
    bool sortedByDigest = false;   // the dearchiver sorts the table when mounting
    bool ignoreCase = false;       // header flag 1: digests over upper-case paths

    TocEntryView Entry(uint32_t index) const { return { entries + size_t(index) * entrySize }; }
    // Entry whose digest is `digest` (bsearch when sorted, else a scan); null
    // bytes when none.
    TocEntryView FindByDigest(const uint8_t digest[16]) const;
    // The manifest: the entry with the all-zero digest.
    TocEntryView FindManifest() const;
    // Entry for an archive path (hashed as the archive was built).
    TocEntryView FindByPath(const char* path) const;
};

// bsearch/qsort order of two digests.
int CompareDigests(const void* a, const void* b);

// The block-size table that follows the TOC, plus the dearchiver's optional
// checkpoint index (a u40 file offset for every 32nd block) that bounds the
// walk over the table.
struct BlockTableView {
    const uint8_t* toc = nullptr;        // TOC entries; the size table follows them
    uint32_t entrySize = 0;
    uint32_t entryCount = 0;
    uint32_t blockSize = 0;
    uint8_t sizeBytes = 2;               // bytes per block-size slot
    uint64_t slotCount = 0;              // slots of the size table
    const uint8_t* checkpoints = nullptr; // optional, 5 bytes per 32 blocks
    bool compressed = true;              // archive compression != none

    static constexpr uint32_t kCheckpointStride = 32;

    const uint8_t* SizeSlot(uint32_t block) const
    {
        return toc + size_t(entrySize) * entryCount + size_t(block) * sizeBytes;
    }
};

// Fills the checkpoint index of `table` (5 bytes for every 32nd block, see
// BlockTableView::checkpoints): the file offset of each such block that belongs to an entry.
void BuildCheckpoints(const BlockTableView& table, std::vector<uint8_t>& checkpoints);

// Where block `blockIndex` of `entry` lives: its stored size, file offset and
// whether it is a compressed block. False when the entry has no such block.
struct BlockLocation {
    uint64_t storedSize = 0;
    uint64_t fileOffset = 0;
    bool compressed = false;
};
bool LocateBlock(const BlockTableView& table, const TocEntryView& entry, uint32_t blockIndex,
                 BlockLocation& out);

// Whether bytes [offset, offset+length) of `entry` can be read straight from
// the archive file (every block covering them is stored uncompressed).
bool IsRangeStored(const BlockTableView& table, const TocEntryView& entry, uint64_t offset,
                   uint64_t length);

} // namespace psarc

namespace psarc {

// The dearchiver's three shared block buffers (decoded blocks and the raw
// bytes of compressed ones), so streams reading the same block of an
// archive decode it once. A buffer being filled is waited for; a filled one
// is shared by any number of readers. At most two buffers hold decoded
// blocks so the raw read of a compressed block always finds one.
class BlockBufferPool {
public:
    static constexpr int kSlots = 3;
    struct Key {
        const void* archive = nullptr;
        uint64_t block = 0;           // archive block index
        bool compressed = false;      // raw bytes rather than decoded data
        bool operator==(const Key& o) const
        {
            return archive == o.archive && block == o.block && compressed == o.compressed;
        }
    };

    static BlockBufferPool& Get();

    // A filled buffer holding `key` (now shared by the caller), else -1.
    int Find(const Key& key);
    // A buffer for `key` of at least `size` bytes. With `lookupFirst`, a
    // filled buffer already holding `key` is returned instead (*found =
    // true, shared); otherwise the buffer comes back for filling.
    int Acquire(const Key& key, size_t size, bool lookupFirst, bool* found);
    // The filler is done: waiters can read the buffer.
    void Publish(int slot);
    // Drops the caller's use; `keep` = the contents stay valid for lookups.
    void Release(int slot, bool keep);
    void ReleasePair(int (&slots)[2], bool keep);
    // Forgets every buffer holding a block of `archive`.
    void Invalidate(const void* archive);
    // Frees the buffers (the dearchiver going away).
    void FreeAll();

    uint8_t* Data(int slot) { return m_slots[slot].buffer.data(); }
    size_t& Length(int slot) { return m_slots[slot].length; }

private:
    struct Slot {
        std::vector<uint8_t> buffer;
        size_t length = 0;
        Key key;
        bool keyValid = false;
        int readers = 0;
        int fillers = 0;
    };
    bool AllocateBuffer(Slot& slot, size_t size);
    int FindLocked(const Key& key, std::unique_lock<std::mutex>& guard);

    std::mutex m_lock;
    std::condition_variable m_changed;
    Slot m_slots[kSlots];
};

} // namespace psarc

class PsarcArchive {
public:
    enum Flags : uint32_t {
        kFlag_IgnoreCase    = 1, // name hashes computed over upper case names
        kFlag_AbsolutePaths = 2, // names start with '/'
    };

    // `problem` (may be null) receives what is wrong when null is returned.
    static std::unique_ptr<PsarcArchive> Open(std::unique_ptr<plat::File> file, const char* path,
                                              std::string* problem = nullptr);
    ~PsarcArchive();

    // Looks up a game path; returns the entry index or -1.
    int Find(const char* gamePath) const;
    std::unique_ptr<FileStream> OpenEntry(int index);

    size_t EntryCount() const { return m_entries.size(); }
    // How long the archive file is, and must be to hold every entry (more = cut short).
    uint64_t FileSize() const;
    uint64_t RequiredSize() const;
    // Uncompressed size of entry `index` (0 for a bad index).
    uint64_t EntrySize(int index) const;
    // Every named entry: its normalised path (NormalizeArchivePath) and index.
    std::vector<std::pair<std::string, int>> NamedEntries() const;
    const std::string& Path() const { return m_path; }
    // The whole decoded entry; empty when it cannot be decoded.
    std::vector<uint8_t> ReadEntry(int index);

    // An entry as the archive stores it, for copying it into another archive.
    struct StoredEntry {
        std::string name;               // as the manifest spells it
        uint8_t digest[16] = {};
        uint64_t size = 0;              // decoded
        uint64_t offset = 0;            // of its bytes in the archive file
        uint64_t storedSize = 0;
        bool hasBlocks = false;         // false: stored whole, without slots in the size table
        std::vector<uint32_t> blockSizes; // the slots: stored size of each block, 0 = a full one
    };
    bool GetStoredEntry(int index, StoredEntry& out) const;
    // Bytes of the archive file.
    bool ReadBytes(uint64_t offset, void* dst, size_t bytes) { return ReadRaw(offset, dst, bytes); }
    uint32_t BlockSize() const { return m_blockSize; }
    uint32_t ArchiveFlags() const { return m_flags; }
    // Whether bytes [0, end) of entry `index` are stored as is (no block
    // up to there is compressed), so they can be read straight from the file.
    bool IsStoredUpTo(int index, uint64_t end) const;
    // The bytes of the archive file that hold bytes [offset, offset + length) of entry
    // `index`: whole blocks when they are compressed.
    bool FileRange(int index, uint64_t offset, uint64_t length, uint64_t* begin, uint64_t* end) const;
    // Reads stored bytes of entry `index` straight from the archive file.
    bool ReadStored(int index, uint64_t offset, void* dst, size_t bytes);

private:
    struct Entry {
        psarc::TocEntryView toc;
        uint32_t firstBlock;
        uint64_t size;
        uint64_t offset;
        std::string name;
    };
    friend class PsarcEntryStream;

    PsarcArchive() = default;
    bool ReadToc();
    bool ReadManifest();
    // Reads the raw (possibly compressed) bytes of one block.
    bool ReadRaw(uint64_t offset, void* dst, size_t bytes);
    // Decodes block `block` of `entry`, whose uncompressed length is `length`.
    bool DecodeBlock(const Entry& entry, uint32_t block, uint8_t* dst, size_t length);
    // The decoding itself, without the shared buffers.
    bool DecodeBlockDirect(const Entry& entry, uint32_t block, uint8_t* dst, size_t length);
    std::vector<uint8_t> ReadWholeEntry(const Entry& entry);
    bool EntryStoredUpTo(const Entry& entry, uint64_t end) const;
    bool ReadStoredRange(const Entry& entry, uint64_t offset, void* dst, size_t bytes);

    std::unique_ptr<plat::File> m_file;
    std::mutex m_fileLock;            // m_file is shared by all entry streams
    std::string m_path;
    std::string m_problem;            // why ReadToc() or ReadManifest() failed
    static constexpr uint32_t kNoBlocks = 0xFFFFFFFF;   // Entry::firstBlock of a stored entry
    uint32_t m_blockSize = 0;
    uint32_t m_flags = 0;
    bool m_compressed = true;
    std::vector<Entry> m_entries;
    std::vector<uint8_t> m_toc;          // the table of contents and block sizes as stored
    std::vector<uint8_t> m_checkpoints;
    psarc::BlockTableView m_table;
    size_t m_blockCount = 0;             // slots of the block size table
    std::unordered_map<std::string, int> m_byName;
};

} // namespace ape::file

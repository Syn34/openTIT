// openTIT - FIOS dearchiver: a media layer that serves the files inside
// PSARC archives. An archive is mounted when it is opened through the layer
// (or with MountArchive); afterwards its files are found either under the
// archive's path without the suffix ("data/level.psarc" -> "data/level/...")
// or by the game paths the archive stores. Everything else goes to the media
// below. Decompression is the port's PSARC reader (ape/file/Psarc).
#pragma once

#include "ape/file/Fios.h"

#include <memory>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <vector>

namespace ape::file { class PsarcArchive; }

namespace ape::file { class FileStream; }

namespace ape::fios {

class DearchiverLayer : public MediaLayer {
public:
    explicit DearchiverLayer(Media* lower);
    ~DearchiverLayer() override;

    std::unique_ptr<plat::File> Open(const std::string& path, uint32_t openFlags) override;
    uint32_t Stat(const std::string& path, StatInfo& out) override;
    uint32_t ReadDirEntry(const std::string& path, uint32_t index, DirEntry& out) override;
    const char* MemoryPurposeName(uint32_t purpose) const override;

    // Memory purposes of the layer's decompression buffers: kPurposeBase
    // + 0..3 (FIOS numbers them after the purposes of the media below).
    static constexpr uint32_t kPurposeBase = 0;
    static constexpr uint32_t kPurposeCount = 4;

    // Mounts the archive at `path` on the media below (a second mount only
    // counts a reference). kError_BadPath when it is missing or not a PSARC.
    uint32_t MountArchive(const std::string& path);
    // Drops one reference; the archive goes when the last one does.
    uint32_t UnmountArchive(const std::string& path);
    // Requests this layer answers from its archives; the rest goes to the media below.
    uint32_t Execute(MediaRequest& request) override;
    uint32_t ExecuteImmediate(MediaRequest& request) override;
    size_t MountedCount() const;
    // Frees what the archives build on demand (the sorted path tables); it
    // is rebuilt when next needed.
    void ReleaseArchiveTables();

    // Archive file suffixes the layer recognises (".psarc" by default).
    bool HasArchiveSuffix(const std::string& path) const;
    // Length of `path` without a recognised archive suffix.
    size_t StripArchiveSuffix(const std::string& path) const;

private:
    struct Archive {
        std::string path;                       // as mounted
        std::string mountPrefix;                // path without the suffix
        std::unique_ptr<file::PsarcArchive> psarc;
        int references = 0;
        int openFiles = 0;
        std::vector<std::string> pathTable;     // sorted entry paths (lazily built)
        std::vector<int> pathIndex;             // entry index of each path
    };
    struct Location {
        Archive* archive = nullptr;
        int entry = -1;
    };

    Archive* FindArchiveByName(const std::string& path);
    Location FindFile(const std::string& path);
    static int ComparePaths(const std::string& a, const std::string& b);
    static void BuildPathTable(Archive& archive);
    static const std::string& ManifestPath(const Archive& archive, size_t index);
    static bool IsDirectChild(const Archive& archive, size_t index, const std::string& directory);
    // Whether manifest path `index` lies below `directory` ("" = root); the
    // first path component under it goes to *child when given.
    static bool ChildComponent(const Archive& archive, size_t index, const std::string& directory,
                               std::string* child);
    // First manifest path index below `directory`, or -1 (lock held).
    static int FindFirstChild(const Archive& archive, const std::string& directory);
    // For a file kept in an archive (or in an archive inside one): the archive's path and
    // where the wanted bytes lie in it.
    bool PathToBlocks(std::string& path, uint64_t& offset, uint64_t& length);
    uint32_t Prefetch(MediaRequest& request);
    // Reads `bytes` at `offset` of a file inside an archive.
    size_t ReadArchiveFile(file::FileStream& stream, uint64_t offset, void* dst, size_t bytes);
    // Entry `index` of `archive` = file `child` of a listed directory.
    uint32_t MakeDirEntry(const Archive& archive, size_t index, const std::string& child, DirEntry& out);
    // Directory `directory` of `archive` (relative to its root), entry `index`.
    uint32_t ReadArchiveDirectory(Archive& archive, const std::string& directory, uint32_t index, DirEntry& out);
    // A direct open needs the entry stored as is; kError_None if so.
    static uint32_t CheckEntryStored(const Archive& archive, int entry, const std::string& path);
    std::unique_ptr<plat::File> OpenDirect(const Location& location, const std::string& path);
    void CloseAllArchives();
    friend class ArchiveEntryFile;
    void ReleaseFile(Archive* archive);

    mutable std::shared_mutex m_archiveLock;    // "dearchiver_rwlock"
    std::mutex m_manifestLock;                  // "dearchiver_manifests_lock"
    std::vector<std::unique_ptr<Archive>> m_archives;
    std::vector<std::string> m_suffixes{".psarc"};
};

} // namespace ape::fios

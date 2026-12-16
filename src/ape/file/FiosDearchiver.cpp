// openTIT - FIOS dearchiver layer. See FiosDearchiver.h.
#include "ape/file/FiosDearchiver.h"

#include "ape/file/FileStream.h"
#include "ape/file/FiosPlatform.h"
#include "ape/file/FiosTrace.h"
#include "ape/file/Psarc.h"
#include "platform/Platform.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace ape::fios {

// An open file inside a mounted archive: reads decode the entry's blocks
// through the PSARC reader. Closing it releases the archive's open count.
class ArchiveEntryFile : public plat::File {
public:
    ArchiveEntryFile(DearchiverLayer* layer, void* archive, std::unique_ptr<file::FileStream> stream)
        : m_layer(layer), m_archive(archive), m_stream(std::move(stream))
    {
    }

    // @func 0x005F4064 fios::dearchiver::executeClose
    // NOTE: the console checks the handle's archive pointer and logs
    // "closing file ... has bad archive ptr"; the PC file holds its archive.
    ~ArchiveEntryFile() override
    {
        m_stream.reset();
        m_layer->ReleaseFile(static_cast<DearchiverLayer::Archive*>(m_archive));
    }

    // @func 0x005F3904 fios::dearchiver::executeRead
    // Past the end of the entry a read returns what is left (EOF for the op).
    size_t Read(void* dst, size_t bytes) override
    {
        const uint64_t size = m_stream->Size();
        if (m_position >= size)
            return 0;
        const size_t want = size_t(std::min<uint64_t>(bytes, size - m_position));
        const size_t got = m_stream->ReadAt(m_position, dst, want);
        m_position += got;
        return got;
    }
    size_t Write(const void*, size_t) override { return 0; }   // archives are read-only
    bool Seek(int64_t offset, int whence) override
    {
        const int64_t base = whence == 1 ? int64_t(m_position) : whence == 2 ? Size() : 0;
        if (base + offset < 0)
            return false;
        m_position = uint64_t(base + offset);
        return true;
    }
    int64_t Tell() const override { return int64_t(m_position); }
    int64_t Size() const override { return int64_t(m_stream->Size()); }

private:
    DearchiverLayer* m_layer;
    void* m_archive;
    std::unique_ptr<file::FileStream> m_stream;
    uint64_t m_position = 0;
};

// @func 0x005EFDD8 fios::dearchiver::dearchiver
DearchiverLayer::DearchiverLayer(Media* lower) : MediaLayer("dearchiver", lower)
{
}

// @func 0x005F0E8C fios::dearchiver::~dearchiver
// @func 0x005F0C38 fios::dearchiver::~dearchiver (deleting)
DearchiverLayer::~DearchiverLayer()
{
    CloseAllArchives();
}

// @func 0x005F0B20 fios::dearchiver::closeAllArchives
void DearchiverLayer::CloseAllArchives()
{
    std::unique_lock<std::shared_mutex> guard(m_archiveLock);
    m_archives.clear();
    file::psarc::BlockBufferPool::Get().FreeAll();
}

// @func 0x005EFF8C fios::dearchiver::hasArchiveSuffix
bool DearchiverLayer::HasArchiveSuffix(const std::string& path) const
{
    return StripArchiveSuffix(path) != path.size();
}

// @func 0x005EF35C fios::dearchiver::stripArchiveSuffix
size_t DearchiverLayer::StripArchiveSuffix(const std::string& path) const
{
    for (const std::string& suffix : m_suffixes) {
        if (path.size() > suffix.size() &&
            platform::StrCaseCompare(path.c_str() + path.size() - suffix.size(), suffix.c_str()) == 0)
            return path.size() - suffix.size();
    }
    return path.size();
}

// @func 0x005EF244 fios::dearchiver::findArchiveByName
DearchiverLayer::Archive* DearchiverLayer::FindArchiveByName(const std::string& path)
{
    for (auto& archive : m_archives) {
        if (archive->path == path)
            return archive.get();
    }
    return nullptr;
}

// @func 0x005F577C fios::dearchiver::openArchive
// Opens the archive file on the media below and reads its TOC and manifest
// (the PSARC reader checks the header).
uint32_t DearchiverLayer::MountArchive(const std::string& path)
{
    {
        std::unique_lock<std::shared_mutex> guard(m_archiveLock);
        if (Archive* existing = FindArchiveByName(path)) {
            ++existing->references;
            return kError_None;
        }
    }
    std::unique_ptr<plat::File> file = MediaLayer::Open(path, kOpen_Read);
    if (!file)
        return kError_BadPath;
    std::unique_ptr<file::PsarcArchive> psarc = file::PsarcArchive::Open(std::move(file), path.c_str());
    if (!psarc)
        return kError_Decompression;
    if (trace::IsEnabled())
        trace::PsarcOpen(-1, path.c_str());
    auto archive = std::make_unique<Archive>();
    archive->path = path;
    archive->mountPrefix = file::NormalizeArchivePath(path.substr(0, StripArchiveSuffix(path)).c_str());
    archive->psarc = std::move(psarc);
    archive->references = 1;
    std::unique_lock<std::shared_mutex> guard(m_archiveLock);
    m_archives.push_back(std::move(archive));
    return kError_None;
}

// @func 0x005F42D8 fios::dearchiver::closeArchive
// NOTE: an archive with files still open stays until they are closed; the
// console refuses the close in that case.
uint32_t DearchiverLayer::UnmountArchive(const std::string& path)
{
    std::unique_lock<std::shared_mutex> guard(m_archiveLock);
    Archive* archive = FindArchiveByName(path);
    if (!archive) {
        platform::Log("fios close archive ... '%s' is not in our list of open archives!\n", path.c_str());
        return kError_BadPath;
    }
    if (--archive->references > 0 || archive->openFiles > 0)
        return kError_None;
    if (trace::IsEnabled())
        trace::PsarcClose(-1, path.c_str());
    m_archives.erase(std::find_if(m_archives.begin(), m_archives.end(),
                                  [archive](const auto& a) { return a.get() == archive; }));
    return kError_None;
}

size_t DearchiverLayer::MountedCount() const
{
    std::shared_lock<std::shared_mutex> guard(m_archiveLock);
    return m_archives.size();
}

void DearchiverLayer::ReleaseFile(Archive* archive)
{
    std::unique_lock<std::shared_mutex> guard(m_archiveLock);
    --archive->openFiles;
    if (archive->references <= 0 && archive->openFiles <= 0)
        m_archives.erase(std::find_if(m_archives.begin(), m_archives.end(),
                                      [archive](const auto& a) { return a.get() == archive; }));
}

// @func 0x005F2FF4 fios::dearchiver::findFileInArchives
// Newest archive first: a path below the archive's mount prefix is looked up
// relative to it, any other path by the game path the archive stores.
// Called with the archive lock held.
DearchiverLayer::Location DearchiverLayer::FindFile(const std::string& path)
{
    const std::string normalized = file::NormalizeArchivePath(path.c_str());
    for (auto it = m_archives.rbegin(); it != m_archives.rend(); ++it) {
        Archive& archive = **it;
        const std::string& prefix = archive.mountPrefix;
        if (!prefix.empty() && normalized.size() > prefix.size() + 1 &&
            normalized.compare(0, prefix.size(), prefix) == 0 && normalized[prefix.size()] == '/') {
            const int entry = archive.psarc->Find(normalized.c_str() + prefix.size() + 1);
            if (entry > 0)
                return { &archive, entry };
        }
        const int entry = archive.psarc->Find(path.c_str());
        if (entry > 0)
            return { &archive, entry };
    }
    return {};
}

// @func 0x005F45FC fios::dearchiver::executeOpen
// Archive files are read-only. Opening an archive itself mounts it (and
// still returns the raw file).
std::unique_ptr<plat::File> DearchiverLayer::Open(const std::string& path, uint32_t openFlags)
{
    {
        std::unique_lock<std::shared_mutex> guard(m_archiveLock);
        const Location location = FindFile(path);
        if (location.archive) {
            if (openFlags & kOpen_Write)
                return nullptr;   // CELL_FIOS_ERROR_READONLY
            if (openFlags & kOpen_Direct)
                return OpenDirect(location, path);
            std::unique_ptr<file::FileStream> stream = location.archive->psarc->OpenEntry(location.entry);
            if (!stream)
                return nullptr;
            ++location.archive->openFiles;
            return std::make_unique<ArchiveEntryFile>(this, location.archive, std::move(stream));
        }
    }
    if (!(openFlags & kOpen_Write) && HasArchiveSuffix(path))
        MountArchive(path);
    return MediaLayer::Open(path, openFlags);
}

// @func 0x005EF8A4 fios::dearchiver::checkSpecialEntry
uint32_t DearchiverLayer::CheckEntryStored(const Archive& archive, int entry, const std::string& path)
{
    if (!archive.psarc->IsStoredUpTo(entry, archive.psarc->EntrySize(entry))) {
        platform::Log("FIOS dearchiver open file '%s' because it's compressed!\n", path.c_str());
        return kError_Decompression;
    }
    return kError_None;
}

// @func 0x005F0FC8 fios::dearchiver::executeReadSpecialFromArchive
// Called with the archive lock held. The data is read straight from the
// archive file (the entry stream takes the stored path for every read).
std::unique_ptr<plat::File> DearchiverLayer::OpenDirect(const Location& location, const std::string& path)
{
    if (CheckEntryStored(*location.archive, location.entry, path) != kError_None)
        return nullptr;
    std::unique_ptr<file::FileStream> stream = location.archive->psarc->OpenEntry(location.entry);
    if (!stream)
        return nullptr;
    ++location.archive->openFiles;
    return std::make_unique<ArchiveEntryFile>(this, location.archive, std::move(stream));
}

// @func 0x005EEEAC fios::dearchiver::getMemoryPurposeName
const char* DearchiverLayer::MemoryPurposeName(uint32_t purpose) const
{
    static const char* const kNames[kPurposeCount] = {
        "PSARC_DECOMPRESS1_64K", "PSARC_DECOMPRESS2_64K", "PSARC_DECOMPRESS3_64K", "PSARC_DECOMPRESS4_64K",
    };
    if (purpose >= kPurposeBase && purpose - kPurposeBase < kPurposeCount)
        return kNames[purpose - kPurposeBase];
    return MediaLayer::MemoryPurposeName(purpose);
}

// @func 0x005F49E8 fios::dearchiver::executeStat
// A file inside an archive is a read-only file of its uncompressed size; a
// mount prefix is a directory.
uint32_t DearchiverLayer::Stat(const std::string& path, StatInfo& out)
{
    {
        std::shared_lock<std::shared_mutex> guard(m_archiveLock);
        const Location location = const_cast<DearchiverLayer*>(this)->FindFile(path);
        if (location.archive) {
            out = StatInfo{};
            out.size = location.archive->psarc->EntrySize(location.entry);
            out.readOnly = true;
            return kError_None;
        }
        const std::string normalized = file::NormalizeArchivePath(path.c_str());
        for (const auto& archive : m_archives) {
            if (!archive->mountPrefix.empty() && archive->mountPrefix == normalized) {
                out = StatInfo{};
                out.isDirectory = true;
                out.readOnly = true;
                return kError_None;
            }
        }
    }
    return MediaLayer::Stat(path, out);
}

// @func 0x005EEFB4 fios::dearchiver::comparePaths
// qsort order of the manifest path table: byte order after case folding.
int DearchiverLayer::ComparePaths(const std::string& a, const std::string& b)
{
    const size_t n = std::min(a.size(), b.size());
    for (size_t i = 0; i < n; ++i) {
        const int ca = std::tolower(static_cast<unsigned char>(a[i]));
        const int cb = std::tolower(static_cast<unsigned char>(b[i]));
        if (ca != cb)
            return ca - cb;
    }
    return a.size() < b.size() ? -1 : a.size() > b.size() ? 1 : 0;
}

// @func 0x005F007C fios::dearchiver::buildManifestPathTable
// Every entry path of the archive, sorted, with its entry index.
void DearchiverLayer::BuildPathTable(Archive& archive)
{
    std::vector<std::pair<std::string, int>> entries = archive.psarc->NamedEntries();
    std::sort(entries.begin(), entries.end(),
              [](const auto& a, const auto& b) { return ComparePaths(a.first, b.first) < 0; });
    archive.pathTable.clear();
    archive.pathIndex.clear();
    for (auto& entry : entries) {
        archive.pathTable.push_back(std::move(entry.first));
        archive.pathIndex.push_back(entry.second);
    }
}

// @func 0x005EF1DC fios::dearchiver::getManifestPath
const std::string& DearchiverLayer::ManifestPath(const Archive& archive, size_t index)
{
    return archive.pathTable[index < archive.pathTable.size() ? index : 0];
}

// @func 0x005EF5C8 fios::dearchiver::isDirectChild
// Whether manifest path `index` lies directly in `directory` ("" = root).
bool DearchiverLayer::IsDirectChild(const Archive& archive, size_t index, const std::string& directory)
{
    const std::string& path = ManifestPath(archive, index);
    const size_t slash = path.rfind('/');
    const size_t parentLength = slash == std::string::npos ? 0 : slash;
    return parentLength == directory.size() && path.compare(0, parentLength, directory) == 0;
}

// @func 0x005EF428 fios::dearchiver::getChildComponent
bool DearchiverLayer::ChildComponent(const Archive& archive, size_t index, const std::string& directory,
                                     std::string* child)
{
    const std::string& path = ManifestPath(archive, index);
    const std::string lead = (directory.empty() || directory == "/") ? std::string() : directory + "/";
    if (path.compare(0, lead.size(), lead) != 0 || path.size() <= lead.size())
        return false;
    if (child) {
        const size_t end = path.find('/', lead.size());
        *child = path.substr(lead.size(), end == std::string::npos ? std::string::npos : end - lead.size());
    }
    return true;
}

// @func 0x005F0D8C fios::dearchiver::releaseArchiveMemory
// NOTE: the console frees each archive's cached TOC buffer here; the PC
// keeps the TOC parsed and frees the path tables instead.
void DearchiverLayer::ReleaseArchiveTables()
{
    std::shared_lock<std::shared_mutex> guard(m_archiveLock);
    std::lock_guard<std::mutex> manifestGuard(m_manifestLock);
    for (auto& archive : m_archives) {
        archive->pathTable.clear();
        archive->pathTable.shrink_to_fit();
        archive->pathIndex.clear();
        archive->pathIndex.shrink_to_fit();
    }
}

// @func 0x005EF6D4 fios::dearchiver::findFirstChild
// Binary search of the sorted path table for the first path starting with
// "<directory>/"; -1 when nothing lies below it.
int DearchiverLayer::FindFirstChild(const Archive& archive, const std::string& directory)
{
    const std::string lead = (directory.empty() || directory == "/") ? std::string() : directory + "/";
    const auto& table = archive.pathTable;
    const auto it = std::lower_bound(table.begin(), table.end(), lead,
                                     [](const std::string& a, const std::string& b) { return ComparePaths(a, b) < 0; });
    if (it == table.end())
        return -1;
    const int index = int(it - table.begin());
    return ChildComponent(archive, size_t(index), directory, nullptr) ? index : -1;
}

// @func 0x005F4DC8 fios::dearchiver::fillDirEntry
// The size is the entry's uncompressed size (what a stat of its path gives).
uint32_t DearchiverLayer::MakeDirEntry(const Archive& archive, size_t index, const std::string& child, DirEntry& out)
{
    out = DirEntry{};
    out.name = child;
    const int entry = archive.pathIndex[index];
    out.size = archive.psarc->EntrySize(entry);
    return kError_None;
}

// @func 0x005F5208 fios::dearchiver::readArchiveDirectory
// Files directly in the directory, then its subdirectories, each once (the
// sorted table keeps each subdirectory's paths together). The path table is
// rebuilt when it was released.
uint32_t DearchiverLayer::ReadArchiveDirectory(Archive& archive, const std::string& directory, uint32_t index,
                                               DirEntry& out)
{
    {
        std::lock_guard<std::mutex> manifestGuard(m_manifestLock);
        if (archive.pathTable.empty())
            BuildPathTable(archive);
        if (archive.pathTable.empty()) {
            platform::Log("fios archive readdir: couldn't rebuild manifest path table!\n");
            return kError_BadPath;
        }
    }
    const int first = FindFirstChild(archive, directory);
    if (first < 0)
        return kError_BadPath;
    uint32_t seen = 0;
    std::string lastDirectory;
    for (size_t i = size_t(first); i < archive.pathTable.size(); ++i) {
        std::string sub;
        if (!ChildComponent(archive, i, directory, &sub))
            break;
        if (IsDirectChild(archive, i, directory)) {
            if (seen++ == index)
                return MakeDirEntry(archive, i, sub, out);
            continue;
        }
        if (sub == lastDirectory)
            continue;
        lastDirectory = sub;
        if (seen++ == index) {
            out = DirEntry{};
            out.name = sub;
            out.isDirectory = true;
            return kError_None;
        }
    }
    return kError_EOF;
}

// @func 0x005F4F90 fios::dearchiver::executeReadDirectory
// The entries of a directory inside an archive (addressed through the mount
// prefix): files directly in it, then its subdirectories, each once.
// Directories not inside an archive go to the media below.
uint32_t DearchiverLayer::ReadDirEntry(const std::string& path, uint32_t index, DirEntry& out)
{
    const std::string normalized = file::NormalizeArchivePath(path.c_str());
    std::unique_lock<std::shared_mutex> guard(m_archiveLock);
    for (auto it = m_archives.rbegin(); it != m_archives.rend(); ++it) {
        Archive& archive = **it;
        const std::string& prefix = archive.mountPrefix;
        if (prefix.empty() || normalized.compare(0, prefix.size(), prefix) != 0 ||
            (normalized.size() > prefix.size() && normalized[prefix.size()] != '/'))
            continue;
        std::string directory = normalized.size() > prefix.size() ? normalized.substr(prefix.size() + 1) : "";
        while (!directory.empty() && directory.back() == '/')
            directory.pop_back();
        const uint32_t result = ReadArchiveDirectory(archive, directory, index, out);
        if (result == kError_BadPath)
            continue;   // nothing of this archive below the directory
        return result;
    }
    guard.unlock();
    return MediaLayer::ReadDirEntry(path, index, out);
}

} // namespace ape::fios

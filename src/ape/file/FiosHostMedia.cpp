// openTIT - FIOS ps3media layer on the PC. See FiosHostMedia.h.
#include "ape/file/FiosHostMedia.h"

#include "ape/file/FiosPlatform.h"
#include "ape/file/FiosTrace.h"
#include "platform/UserFiles.h"

#include <algorithm>
#include <atomic>
#include <bitset>
#include <filesystem>
#include <cstdio>
#include <cstring>
#include <mutex>

namespace ape::fios::hostmedia {

namespace {

// cellFs open flags.
enum : int32_t {
    kO_RdOnly = 0, kO_WrOnly = 1, kO_RdWr = 2,
    kO_Creat = 0x40, kO_Trunc = 0x200, kO_Append = 0x400, kO_Bit12 = 0x1000,
};

// FIOS open flag bits beyond read / write.
enum : uint32_t {
    kFios_Create   = 0x4,
    kFios_Truncate = 0x8,
    kFios_Append   = 0x800,
};

struct RecordPool {
    std::mutex lock;   // the console's "ps3HDDLock"
    std::bitset<kMaxOpenFiles> used;
    FileRecord records[kMaxOpenFiles];
};

RecordPool& Pool()
{
    // Never destroyed: files can still be closed while the program's statics go.
    static RecordPool* pool = new RecordPool;
    return *pool;
}

} // namespace

// @func 0x00605E10 fios::ps3media::ActionName
const char* ActionName(uint32_t action)
{
    static const char* const kNames[] = {
        "MEDIA_LOADPRX", "MEDIA_SEEK", "MEDIA_SEEK_4K", "MEDIA_READ_SETUP", "MEDIA_READ_4K",
        "MEDIA_WRITE_SETUP", "MEDIA_WRITE_4K", "MEDIA_STAT", "MEDIA_OPEN", "MEDIA_CLOSE",
        "MEDIA_GETDIRENTRIES", "MEDIA_CREATEDIR", "MEDIA_UNLINK", "MEDIA_SYNC", "MEDIA_LOADSPU",
    };
    return action < sizeof(kNames) / sizeof(kNames[0]) ? kNames[action] : nullptr;
}

// @func 0x00605DD4 fios::ps3media::ResetPosition
void ResetPosition(IoPosition* position)
{
    if (position)
        *position = IoPosition{};
}

// @func 0x00605DEC fios::ps3media::UnhandledEventError
uint32_t UnhandledEventError(bool mediaRemoved)
{
    return mediaRemoved ? kError_MediaGone : kError_UnknownCallbackEvent;
}

// @func 0x00605EF0 fios::ps3media::ToCellFsFlags
int32_t ToCellFsFlags(uint32_t flags)
{
    int32_t fs = kO_RdOnly;
    switch (flags & (kOpen_Read | kOpen_Write)) {
    case kOpen_Write: fs = kO_WrOnly; break;
    case kOpen_Read | kOpen_Write: fs = kO_RdWr; break;
    default: break;
    }
    if (flags & kFios_Create)
        fs |= kO_Creat;
    if (flags & kFios_Truncate)
        fs |= kO_Trunc;
    // As on the console: a creating open always gets O_APPEND; otherwise FIOS
    // bit 0x800 maps to cellFs bit 0x1000 (NOTE: meaning of that bit unverified).
    if (flags & kFios_Create)
        fs |= kO_Append;
    else if (flags & kFios_Append)
        fs |= kO_Bit12;
    return fs;
}

plat::File::Mode ToHostMode(uint32_t flags)
{
    if (!(flags & kOpen_Write))
        return plat::File::Mode::Read;
    return (flags & kFios_Append) ? plat::File::Mode::Append : plat::File::Mode::Write;
}

// @func 0x00605F58 fios::ps3media::MapFsError
uint32_t MapFsError(int32_t fsError)
{
    if (fsError >= 0)
        return kError_None;
    switch (uint32_t(fsError)) {
    case 0x80010002: case 0x80010006: case 0x8001002E: case 0x80010034: // ENOENT, EFAULT?, path errors
        return kError_BadPath;
    case 0x80010003: case 0x8001002B: case 0x8001002D: case 0x8001002F: case 0x8001003A: // EIO / not mounted
        return kError_MediaGone;
    case 0x80010004: return kError_NoMem;
    case 0x8001001C: return kError_EOF;
    case 0x80010026: return kError_ReadOnly;
    case 0x80010009: case 0x80010029: return kError_Access;
    case 0x8001002A: return kError_BadHandle;
    default: return uint32_t(fsError);
    }
}

// @func 0x006060D8 fios::ps3media::AllocateRecord
FileRecord* AllocateRecord()
{
    RecordPool& pool = Pool();
    std::lock_guard<std::mutex> guard(pool.lock);
    for (int i = 0; i < kMaxOpenFiles; ++i) {
        if (!pool.used[i]) {
            pool.used[i] = true;
            pool.records[i] = FileRecord{};
            return &pool.records[i];
        }
    }
    return nullptr;
}

// @func 0x0060614C fios::ps3media::FindRecord
FileRecord* FindRecord(int32_t fd)
{
    RecordPool& pool = Pool();
    std::lock_guard<std::mutex> guard(pool.lock);
    for (int i = 0; i < kMaxOpenFiles; ++i)
        if (pool.used[i] && pool.records[i].fd == fd)
            return &pool.records[i];
    return nullptr;
}

// @func 0x00606290 fios::ps3media::ReleaseRecord
void ReleaseRecord(FileRecord* record)
{
    RecordPool& pool = Pool();
    const ptrdiff_t index = record - pool.records;
    if (index < 0 || index >= kMaxOpenFiles)
        return;
    std::lock_guard<std::mutex> guard(pool.lock);
    pool.records[index].file.reset();
    pool.used[size_t(index)] = false;
}

// @func 0x006062F4 fios::ps3media::RootExists
bool RootExists(const std::string& root)
{
    if (trace::IsEnabled())
        trace::IoText(0, "cellFsStat", root.c_str());
    std::error_code ec;
    return std::filesystem::exists(plat::HostPath(plat::ToHostPath(root.c_str())), ec);
}

// @func 0x00606374 fios::ps3media::BuildPath
char* BuildPath(const std::string& root, const char* relative, char* out, size_t capacity)
{
    if (!capacity)
        return out;
    std::string path = root;
    if (!path.empty() && path.back() != '/')
        path += '/';
    // Without a root the path is the caller's own, which may be absolute.
    while (!root.empty() && *relative == '/')
        ++relative;
    path += relative;
    while (path.size() > 1 && path.back() == '/')
        path.pop_back();
    std::snprintf(out, capacity, "%s", path.c_str());
    return out;
}

// @func 0x006064B8 fios::ps3media::Reopen
uint32_t Reopen(const std::string& root, FileRecord& record)
{
    char fullPath[512];
    BuildPath(root, record.path, fullPath, sizeof(fullPath));
    // Never create, truncate or append on a reopen.
    const uint32_t flags = record.openFlags & ~(kFios_Create | kFios_Truncate);
    if (trace::IsEnabled())
        trace::IoText(0, record.secureData ? "cellFsSdataOpen" : "cellFsOpen", fullPath);

    record.file = plat::File::Open(fullPath, ToHostMode(flags));
    if (!record.file) {
        // Still gone: give the drive a moment before the caller retries.
        record.fd = -1;
        plat::SleepUsec(500000);
        return kError_MediaGone;
    }

    const uint64_t size = uint64_t(record.file->Size());
    if (size != record.size) {
        platform::Log("Error, size of file '%s' after reopen (%lld) doesn't match original size (%lld)\n",
                      fullPath, (long long)size, (long long)record.size);
        if (trace::IsEnabled())
            trace::IoText(0, "cellFsClose", fullPath);
        record.file.reset();
        record.fd = -1;
        return kError_None;
    }
    record.position = -1; // seek before the next read
    return kError_None;
}

// @func 0x00606AB8 fios::ps3media::CloseDirectory
void CloseDirectory(DirectoryCursor& cursor)
{
    std::lock_guard<std::mutex> guard(cursor.lock);
    cursor.names.clear();
    cursor.path.clear();
    cursor.open = false;
}

// @func 0x00606B80 fios::ps3media::GetDirectoryEntry
uint32_t GetDirectoryEntry(const std::string& root, DirectoryCursor& cursor, const char* relative, uint32_t index,
                           std::string& outName, bool& outIsDirectory)
{
    std::lock_guard<std::mutex> guard(cursor.lock);
    // A listing of another directory, or a rewind, starts over.
    if (!cursor.open || cursor.path != relative || index == 0) {
        char fullPath[512];
        BuildPath(root, relative, fullPath, sizeof(fullPath));
        if (trace::IsEnabled())
            trace::IoText(0, "cellFsOpendir", fullPath);
        std::error_code ec;
        std::filesystem::directory_iterator it(plat::HostPath(plat::ToHostPath(fullPath)), ec);
        if (ec) {
            cursor.open = false;
            return ec == std::errc::no_such_file_or_directory ? uint32_t(kError_BadPath) : uint32_t(kError_MediaGone);
        }
        cursor.names.clear();
        for (const auto& entry : it) {
            std::string name = entry.path().filename().string();
            if (entry.is_directory(ec))
                name += '/';
            cursor.names.push_back(std::move(name));
        }
        std::sort(cursor.names.begin(), cursor.names.end());   // the host's order is not stable
        cursor.path = relative;
        cursor.open = true;
    }
    if (index >= cursor.names.size()) {
        if (trace::IsEnabled())
            trace::IoText(0, "cellFsClosedir", cursor.path.c_str());
        cursor.open = false;
        return kError_EOF;
    }
    const std::string& name = cursor.names[index];
    outIsDirectory = !name.empty() && name.back() == '/';
    outName = outIsDirectory ? name.substr(0, name.size() - 1) : name;
    return kError_None;
}

// @func 0x00607270 fios::ps3media::RecoverMedia
uint32_t RecoverMedia(const std::string& root)
{
    if (!RootExists(root)) {
        platform::Log("Waiting for media %s\n", root.c_str());
        // The console waits for as long as it takes. NOTE: the port gives up after a minute,
        // so that a drive that is gone for good ends in an error and not in a hang.
        for (int tries = 0; !RootExists(root); ++tries) {
            if (tries == 600)
                return kError_MediaGone;
            plat::SleepUsec(100000);
        }
    }

    RecordPool& pool = Pool();
    int failures = 0;
    {
        std::lock_guard<std::mutex> guard(pool.lock);
        for (int i = 0; i < kMaxOpenFiles; ++i) {
            if (!pool.used[i])
                continue;
            FileRecord& record = pool.records[i];
            if (Reopen(root, record) != kError_None || !record.file)
                ++failures;
        }
    }
    if (failures) {
        platform::Log("Failures while trying to recover open files on media %s\n", root.c_str());
        platform::Log("Was the wrong disc re-inserted?\n");
        return kError_MediaGone;
    }
    platform::Log("Recovered open files on media %s\n", root.c_str());
    platform::Log("Media %s is ready\n", root.c_str());
    return kError_None;
}

} // namespace ape::fios::hostmedia

namespace ape::fios {

using namespace hostmedia;

namespace {

constexpr int kMaxRetries = 3;

// A file of a host media: a record of its pool, read and written by requests, so that a
// file whose drive went away and came back goes on where it was.
class RecordFile final : public plat::File {
public:
    RecordFile(HostMedia* media, int32_t fd, uint64_t size, bool writable)
        : m_media(media), m_fd(fd), m_size(size), m_writable(writable) {}
    ~RecordFile() override
    {
        MediaRequest request;
        request.command = MediaCommand::Close;
        request.fd = m_fd;
        m_media->Execute(request);
    }
    size_t Read(void* dst, size_t bytes) override
    {
        MediaRequest request;
        request.command = MediaCommand::Read;
        request.buffer = dst;
        return size_t(Transfer(request, bytes));
    }
    size_t Write(const void* src, size_t bytes) override
    {
        if (!m_writable)
            return 0;
        MediaRequest request;
        request.command = MediaCommand::Write;
        request.source = src;
        const uint64_t done = Transfer(request, bytes);
        m_size = std::max(m_size, m_position);
        return size_t(done);
    }
    bool Seek(int64_t offset, int whence) override
    {
        const int64_t base = whence == SEEK_CUR ? int64_t(m_position) : whence == SEEK_END ? int64_t(m_size) : 0;
        if (base + offset < 0)
            return false;
        m_position = uint64_t(base + offset);
        return true;
    }
    int64_t Tell() const override { return int64_t(m_position); }
    int64_t Size() const override { return int64_t(m_size); }

private:
    uint64_t Transfer(MediaRequest& request, size_t bytes)
    {
        request.fd = m_fd;
        request.offset = m_position;
        request.length = bytes;
        m_media->Execute(request);
        m_position += request.transferred;
        return request.transferred;
    }

    HostMedia* m_media;
    int32_t m_fd;
    uint64_t m_size;
    uint64_t m_position = 0;
    bool m_writable;
};

std::atomic<int32_t> s_nextFd{ 0 };

} // namespace

// Every command of the bottom media. One that fails because the drive is gone waits for it
// (RecoverMedia opens the files again) and is tried again.
// NOTE: loading SPU and PRX images (commands 18 and 19 of the console) has no PC meaning.
// @func 0x00607AB0 fios::ps3media::execute
uint32_t HostMedia::Execute(MediaRequest& request)
{
    char path[512];
    const std::string relative = m_root.empty() ? plat::StripDataRoot(request.path) : request.path;
    BuildPath(m_root, relative.c_str(), path, sizeof(path));
    const bool traced = trace::IsEnabled();
    auto finish = [&request](uint32_t error) { return request.error = error; };
    // Whether a failed command should be tried again: the root is gone and came back.
    int retries = 0;
    auto recovered = [&] {
        if (RootExists(m_root) || retries++ >= kMaxRetries)
            return false;
        std::unique_lock<std::shared_mutex> guard(m_media->recoverLock);
        const bool back = RecoverMedia(m_root) == kError_None;
        if (back && traced)
            trace::Retry(0);
        return back;
    };

    switch (request.command) {
    case MediaCommand::Init:
        request.info->sectorSize = 512;
        request.info->available = RootExists(m_root);
        ++request.info->layers;
        return finish(kError_None);

    case MediaCommand::InitTimes:
        // NOTE: values for a PC's drive; the console gives those of its disc and hard disk.
        request.times->perOp = 200.0;
        request.times->perPath = 2000.0;
        request.times->perKiB = 30.0;
        return finish(kError_None);

    case MediaCommand::Open: {
        if (traced)
            trace::IoText(0, "cellFsOpen", path);
        const bool writable = (request.openFlags & kOpen_Write) != 0;
        std::unique_ptr<plat::File> file = plat::File::Open(path, ToHostMode(request.openFlags));
        if (!file)
            return finish(kError_BadPath);
        FileRecord* record = AllocateRecord();
        if (!record) {
            platform::Log("%s: more than %d files are open\n", path, kMaxOpenFiles);
            return finish(kError_NoMem);
        }
        record->openFlags = request.openFlags;
        platform::StrLCopy(record->path, relative.c_str(), sizeof(record->path));
        record->size = uint64_t(std::max<int64_t>(file->Size(), 0));
        record->file = std::move(file);
        const int32_t fd = s_nextFd++ & 0x7FFFFFFF;
        *request.outFile = std::make_unique<RecordFile>(this, fd, record->size, writable);
        record->fd = fd;
        return finish(kError_None);
    }

    case MediaCommand::Close: {
        FileRecord* record = FindRecord(request.fd);
        if (!record)
            return finish(kError_BadHandle);
        if (traced)
            trace::IoText(0, "cellFsClose", record->path);
        ReleaseRecord(record);
        return finish(kError_None);
    }

    case MediaCommand::Read:
    case MediaCommand::Write: {
        const bool reading = request.command == MediaCommand::Read;
        for (;;) {
            uint64_t expected = request.length;
            {
                std::shared_lock<std::shared_mutex> guard(m_media->recoverLock);
                FileRecord* record = FindRecord(request.fd);
                if (!record)
                    return finish(kError_BadHandle);
                BuildPath(m_root, record->path, path, sizeof(path));
                if (reading) {
                    if (request.offset >= record->size && !(record->openFlags & kOpen_Write))
                        return finish(kError_EOF);
                    expected = std::min(expected, record->size - std::min(request.offset, record->size));
                }
                if (record->file) {
                    // Reads that go on where the last one ended need no seek.
                    const uint64_t at = request.offset + request.transferred;
                    if (record->position != int64_t(at) || !reading)
                        record->position = record->file->Seek(int64_t(at), SEEK_SET) ? int64_t(at) : -1;
                    if (record->position >= 0) {
                        const size_t left = size_t(expected - request.transferred);
                        if (traced)
                            trace::IoWithLength(0, reading ? "cellFsRead" : "cellFsWrite", left, path);
                        const size_t done =
                            reading ? record->file->Read(static_cast<uint8_t*>(request.buffer) + request.transferred, left)
                                    : record->file->Write(static_cast<const uint8_t*>(request.source) + request.transferred, left);
                        request.transferred += done;
                        record->position += int64_t(done);
                        if (!reading)
                            record->size = std::max(record->size, uint64_t(record->position));
                    }
                }
            }
            if (request.transferred == expected)
                return finish(expected == request.length ? kError_None : kError_EOF);
            platform::Log("Short %s at offset %lld: xfer was only %lld of %lld bytes: %s\n", reading ? "read" : "write",
                          (long long)request.offset, (long long)request.transferred, (long long)expected, path);
            if (!recovered())
                return finish(RootExists(m_root) ? uint32_t(reading ? kError_EOF : fios::kError_Access)
                                                 : uint32_t(kError_MediaGone));
        }
    }

    case MediaCommand::Sync: {
        // Writes go to the host right away.
        return finish(FindRecord(request.fd) ? kError_None : kError_BadHandle);
    }

    case MediaCommand::Stat:
        if (traced)
            trace::IoText(0, "cellFsStat", path);
        return finish(StatHostPath(plat::ToHostPath(path), *request.outStat));

    case MediaCommand::ReadDir: {
        std::string name;
        bool isDirectory = false;
        const uint32_t error = GetDirectoryEntry(m_root, m_media->directory, request.path.c_str(),
                                                 uint32_t(request.offset), name, isDirectory);
        if (error != kError_None)
            return finish(error);
        *request.outEntry = DirEntry{};
        request.outEntry->name = name;
        request.outEntry->isDirectory = isDirectory;
        StatInfo stat;
        if (!isDirectory && StatHostPath(plat::ToHostPath((std::string(path) + "/" + name).c_str()), stat) == kError_None)
            request.outEntry->size = stat.size;
        return finish(kError_None);
    }

    case MediaCommand::CreateDir:
        if (traced)
            trace::IoText(0, "cellFsMkdir", path);
        return finish(CreateHostDirectory(plat::ToWritablePath(path)));

    case MediaCommand::Unlink: {
        // A listing that is open may hold the name.
        CloseDirectory(m_media->directory);
        if (traced)
            trace::IoText(0, "cellFsUnlink", path);
        return finish(UnlinkHostPath(plat::ToWritablePath(path)));
    }

    case MediaCommand::Prefetch: {
        // Reading the bytes once leaves them in the host's file cache.
        std::unique_ptr<plat::File> file = plat::File::Open(path, plat::File::Mode::Read);
        if (!file)
            return finish(kError_BadPath);
        std::vector<uint8_t> scratch(0x10000);
        file->Seek(int64_t(request.offset), SEEK_SET);
        while (request.transferred < request.length) {
            const size_t want = size_t(std::min<uint64_t>(scratch.size(), request.length - request.transferred));
            const size_t got = file->Read(scratch.data(), want);
            request.transferred += got;
            if (got < want)
                break;
        }
        return finish(kError_None);
    }

    case MediaCommand::PathToBlocks:
        // Files of the host have no blocks to name.
        return finish(kError_None);
    }
    return finish(kError_BadParam);
}

// The media's file requests, one by one.

std::unique_ptr<plat::File> HostMedia::Open(const std::string& path, uint32_t openFlags)
{
    std::unique_ptr<plat::File> file;
    MediaRequest request;
    request.command = MediaCommand::Open;
    request.path = path;
    request.openFlags = openFlags;
    request.outFile = &file;
    Execute(request);
    return file;
}

uint32_t HostMedia::Stat(const std::string& path, StatInfo& out)
{
    MediaRequest request;
    request.command = MediaCommand::Stat;
    request.path = path;
    request.outStat = &out;
    return Execute(request);
}

uint32_t HostMedia::ReadDirEntry(const std::string& path, uint32_t index, DirEntry& out)
{
    MediaRequest request;
    request.command = MediaCommand::ReadDir;
    request.path = path;
    request.offset = index;
    request.outEntry = &out;
    return Execute(request);
}

uint32_t HostMedia::MakeDirectory(const std::string& path)
{
    MediaRequest request;
    request.command = MediaCommand::CreateDir;
    request.path = path;
    return Execute(request);
}

uint32_t HostMedia::Unlink(const std::string& path)
{
    MediaRequest request;
    request.command = MediaCommand::Unlink;
    request.path = path;
    return Execute(request);
}

} // namespace ape::fios

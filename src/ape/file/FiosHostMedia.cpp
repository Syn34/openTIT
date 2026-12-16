// openTIT - FIOS ps3media layer on the PC. See FiosHostMedia.h.
#include "ape/file/FiosHostMedia.h"

#include "ape/file/FiosPlatform.h"
#include "ape/file/FiosTrace.h"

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
    static RecordPool pool;
    return pool;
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
    return plat::FileExists(root.c_str());
}

// @func 0x00606374 fios::ps3media::BuildPath
char* BuildPath(const std::string& root, const char* relative, char* out, size_t capacity)
{
    if (!capacity)
        return out;
    std::string path = root;
    if (!path.empty() && path.back() != '/')
        path += '/';
    while (*relative == '/')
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
        std::filesystem::directory_iterator it(plat::ToHostPath(fullPath), ec);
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
        while (!RootExists(root))
            plat::SleepUsec(100000);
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

// openTIT - FIOS "ps3media" layer on the PC: the leaf media that opens files
// below a root directory. On the console it wraps cellFs (and cellFsSdata for
// encrypted files) and keeps a fixed pool of 256 open-file records; here the
// same records hold platform files.
#pragma once

#include "ape/file/Fios.h"
#include "platform/Platform.h"

#include <cstdint>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <vector>

namespace plat { class File; }

namespace ape::fios::hostmedia {

// Errors the media layer reports beyond those in Fios.h.
enum : uint32_t {
    kError_UnknownCallbackEvent = 0x80010702,
    kError_Access               = 0x8001070E,
    kError_ReadOnly             = 0x80010710,
    kError_MediaGone            = 0x80010713,
};

// Media actions (the media-request kinds the scheduler hands the leaf media).
enum class Action : uint32_t {
    LoadPrx, Seek, Seek4K, ReadSetup, Read4K, WriteSetup, Write4K, Stat, Open, Close,
    GetDirEntries, CreateDir, Unlink, Sync, LoadSpu,
};
const char* ActionName(uint32_t action);

// A file position cursor: offset + a pending-request count.
struct IoPosition {
    uint64_t offset = 0;
    uint32_t pending = 0;
};
void ResetPosition(IoPosition* position);

// One open file of the media.
struct FileRecord {
    int32_t fd = -1;                    // -1 while closed (after media loss)
    int64_t position = -1;              // -1 = unknown, seek before reading
    uint64_t reserved = 0;
    uint32_t openFlags = 0;             // FIOS open flags
    char path[260] = {};                // path relative to the media root
    uint64_t size = 0;                  // size when first opened
    bool secureData = false;            // console: opened through cellFsSdata
    std::unique_ptr<plat::File> file;
};

static constexpr int kMaxOpenFiles = 256;
FileRecord* AllocateRecord();
FileRecord* FindRecord(int32_t fd);
void ReleaseRecord(FileRecord* record);

// Result of an event the media cannot handle: media gone while the disc is
// out, "unknown event" otherwise.
uint32_t UnhandledEventError(bool mediaRemoved);

// FIOS open flags -> host open mode (console: cellFs O_* bits).
plat::File::Mode ToHostMode(uint32_t fiosOpenFlags);
// cellFs O_* flags for FIOS open flags (kept for the record bookkeeping).
int32_t ToCellFsFlags(uint32_t fiosOpenFlags);
// cellFs error code -> FIOS error code (0 for success codes).
uint32_t MapFsError(int32_t fsError);

// Whether the media root exists.
bool RootExists(const std::string& root);
// "<root>/<relative>" with leading slashes of `relative` and trailing slashes
// of the result removed; writes at most `capacity` bytes.
char* BuildPath(const std::string& root, const char* relative, char* out, size_t capacity);
// Opens `record` again after the media came back; checks the file still has
// its original size. kError_None, or kError_MediaGone after waiting a moment
// when it is still unavailable.
uint32_t Reopen(const std::string& root, FileRecord& record);

// Directory listing kept open between GETDIRENTRIES requests (the console
// keeps one cellFs directory handle per media, guarded by a lock).
struct DirectoryCursor {
    std::mutex lock;
    std::string path;                  // relative path of the open listing
    std::vector<std::string> names;    // entries; directories end in '/'
    bool open = false;
};
void CloseDirectory(DirectoryCursor& cursor);
// Entry `index` of directory `relative`: its name, and whether it is a
// directory. kError_EOF past the last entry.
uint32_t GetDirectoryEntry(const std::string& root, DirectoryCursor& cursor, const char* relative, uint32_t index,
                           std::string& outName, bool& outIsDirectory);

// State of one host media: its open listing, and the lock that keeps requests out while the
// files of a lost media are opened again.
struct MediaState {
    DirectoryCursor directory;
    std::shared_mutex recoverLock;
};

// After the media was lost: waits until the root is back, then reopens every
// open file record. Returns kError_None when all files came back.
uint32_t RecoverMedia(const std::string& root);

} // namespace ape::fios::hostmedia

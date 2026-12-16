// File access used by the 989snd/MultiStream loaders (the original wrapped cellFs*).
// On PC the descriptors are small integers indexing a table of plat::File objects.
#pragma once

#include <cstdint>

namespace snd::file {

// Error codes the original wrappers return.
enum : int32_t {
    kErrOpen = -2,
    kErrSeek = -3,
    kErrRead = -4,
    kErrClose = -5,
};

// Opens `path` read-only. On success stores the descriptor and returns 0; on failure stores
// -1 and returns kErrOpen.
int32_t OpenRead(const char* path, int32_t* outFd);
// Same, for the stream loader: returns 1 on success, kErrOpen on failure.
int32_t OpenStreamFile(const char* path, int32_t* outFd);
// Seek with whence 0=set, 1=current, 2=end. Returns the new position or kErrSeek.
int64_t Seek(int32_t fd, int64_t offset, int32_t whence);
// Reads up to `bytes`; stores the count read (0 on error) in *outRead when non-null.
int32_t Read(int32_t fd, void* dst, uint64_t bytes, uint32_t* outRead);
// Writes `bytes` from `src`; stores the count written in *outWritten when non-null. 0 or -1.
int32_t Write(int32_t fd, const void* src, uint64_t bytes, uint32_t* outWritten);
// Closes a descriptor: 0 or kErrClose.
int32_t Close(int32_t fd);
// Closes the descriptor held in *fd: 0 or -1.
int32_t CloseHandle(const int32_t* fd);
// Async I/O subsystem init/shutdown for a mount point. The host has no such subsystem, so
// both succeed (0) immediately.
int32_t AioInit(const char* mountPoint);
int32_t AioFinish(const char* mountPoint);

// Game-supplied file callbacks (SndFileInterface). Every slot must be filled.
struct FileInterface {
    void* open_0;
    void* reserved_4;
    void* seek_8;
    void* read_C;
    void* close_10;
    void* asyncOpen_14;
    void* asyncIsOpenComplete_18;
    void* asyncOpenBitstream_1C;
    void* asyncRead_20;
    void* asyncIsReadComplete_24;
    void* asyncCloseBitstream_28;
    void* asyncClose_2C;
};
// 0 when complete, -0x6E (after logging the first missing callback) otherwise.
int32_t ValidateFileInterface(const FileInterface* fi);

// Interface the stream loaders use: the library default, or a validated copy of the
// game's interface (snd_SetFileInterface; null restores the default).
extern FileInterface g_defaultFileInterface;
extern const FileInterface* g_fileInterface;
void SetFileInterface(const FileInterface* fi);

}  // namespace snd::file

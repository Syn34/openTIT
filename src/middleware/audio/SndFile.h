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
//
// Every callback also receives the stream descriptor's user context. Deadlines are in
// milliseconds, priorities are the library's stream classes (-2 .. -8). An asynchronous open
// stores a request value of the callback's choosing in *request (-1 when it fails); the
// other asynchronous calls get that value back, with the index of the stream channel
// (`file`) and of the read slot of that channel (`slot`).
struct FileInterface {
    int32_t (*open_0)(const char* path, int32_t* fd, int32_t deadlineMs, int32_t priority, int32_t userContext);
    int32_t (*rateHint_4)(int32_t fd, uint32_t bitsPerSecond, int32_t reserved);  // optional
    // Returns the new position or a negative error.
    int64_t (*seek_8)(int32_t fd, int64_t offset, int32_t whence, int32_t userContext);
    int32_t (*read_C)(int32_t fd, void* dst, uint64_t size, uint32_t* got, int32_t deadlineMs, int32_t priority,
                      int32_t userContext);
    int32_t (*close_10)(int32_t fd, int32_t userContext);
    int32_t (*asyncOpen_14)(const char* path, intptr_t* request, int32_t deadlineMs, int32_t priority,
                            int32_t userContext, int32_t file);
    // 1 complete, 0 still running, negative on error (same for asyncIsReadComplete).
    int32_t (*asyncIsOpenComplete_18)(intptr_t request, int32_t userContext, int32_t file);
    int32_t (*asyncOpenBitstream_1C)(intptr_t request, int32_t userContext, int32_t file);
    int32_t (*asyncRead_20)(intptr_t request, void* buffer, uint32_t size, int64_t offset, int32_t deadlineMs,
                            int32_t priority, int32_t userContext, int32_t file, int32_t slot);
    int32_t (*asyncIsReadComplete_24)(intptr_t request, int32_t userContext, int32_t file, int32_t slot);
    int32_t (*asyncCloseBitstream_28)(intptr_t request, int32_t userContext, int32_t file);
    int32_t (*asyncClose_2C)(intptr_t request, int32_t userContext, int32_t file);
};
// 0 when complete, -0x6E (after logging the first missing callback) otherwise.
int32_t ValidateFileInterface(const FileInterface* fi);

// Interface the stream loaders use: the library default, or a validated copy of the
// game's interface (snd_SetFileInterface; null restores the default).
extern const FileInterface g_defaultFileInterface;
extern const FileInterface* g_fileInterface;
void SetFileInterface(const FileInterface* fi);

}  // namespace snd::file

// openTIT - File access callbacks the sound library streams its files with
// (0x0044C10C-0x0044C374). The console routes them through FIOS; here they
// sit on plat::File. Handles are small integers, 0 is never used.
#include "sly/game/AudioSystem.h"

#include "ape/core/ApeString.h"
#include "platform/Platform.h"

#include <map>
#include <memory>
#include <mutex>

namespace sly {
namespace audio {

namespace {

// Error codes the library expects from each callback.
constexpr int kOpenFailed = -2;
constexpr int kSeekFailed = -3;
constexpr int kReadFailed = -4;
constexpr int kCloseFailed = -5;

std::mutex g_filesLock;
std::map<int32_t, std::unique_ptr<plat::File>> g_files;
int32_t g_nextHandle = 1;

plat::File* FindFile(int32_t handle)
{
    auto it = g_files.find(handle);
    return it == g_files.end() ? nullptr : it->second.get();
}

} // namespace

// @func 0x0044C10C AudioFileOpen
int AudioFileOpen(const char* path, int32_t* handle)
{
    char name[0x100];
    ape::StrNCopy(name, path, sizeof(name));
    name[sizeof(name) - 1] = '\0';
    std::unique_ptr<plat::File> file = plat::File::Open(name, plat::File::Mode::Read);
    if (!file)
        return kOpenFailed;
    std::lock_guard<std::mutex> guard(g_filesLock);
    const int32_t id = g_nextHandle++;
    g_files[id] = std::move(file);
    *handle = id;
    return 0;
}

// @func 0x0044C1E4 AudioFileSeek
// 'whence' 0 is from the start, 2 from the end; anything else is relative.
int AudioFileSeek(int32_t handle, int64_t offset, int whence)
{
    int origin = 1;
    if (whence == 0)
        origin = 0;
    else if (whence == 2)
        origin = 2;
    std::lock_guard<std::mutex> guard(g_filesLock);
    plat::File* file = FindFile(handle);
    return (file && file->Seek(offset, origin)) ? 0 : kSeekFailed;
}

// @func 0x0044C288 AudioFileRead
int AudioFileRead(int32_t handle, void* buffer, int64_t size, int32_t* bytesRead)
{
    if (bytesRead)
        *bytesRead = 0;
    std::lock_guard<std::mutex> guard(g_filesLock);
    plat::File* file = FindFile(handle);
    if (!file || file->Read(buffer, static_cast<size_t>(size)) != static_cast<size_t>(size))
        return kReadFailed;
    if (bytesRead)
        *bytesRead = static_cast<int32_t>(size);
    return 0;
}

// @func 0x0044C374 AudioFileClose
int AudioFileClose(int32_t handle)
{
    std::lock_guard<std::mutex> guard(g_filesLock);
    return g_files.erase(handle) ? 0 : kCloseFailed;
}

} // namespace audio
} // namespace sly

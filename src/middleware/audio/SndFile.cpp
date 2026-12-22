// 989snd file access on top of plat::File. See SndFile.h.
#include "middleware/audio/SndFile.h"

#include <memory>
#include <mutex>
#include <vector>

#include "middleware/audio/MsRing.h"
#include "middleware/audio/SndLog.h"
#include "middleware/audio/SndSynth.h"
#include "ape/file/FileStream.h"
#include "platform/Platform.h"

namespace snd::file {

namespace {
std::mutex g_tableLock;
std::vector<std::unique_ptr<plat::File>> g_files;  // index = descriptor

int32_t Register(std::unique_ptr<plat::File> f) {
    std::lock_guard<std::mutex> lock(g_tableLock);
    for (size_t i = 0; i < g_files.size(); ++i) {
        if (!g_files[i]) {
            g_files[i] = std::move(f);
            return static_cast<int32_t>(i);
        }
    }
    g_files.push_back(std::move(f));
    return static_cast<int32_t>(g_files.size() - 1);
}

plat::File* Lookup(int32_t fd) {
    std::lock_guard<std::mutex> lock(g_tableLock);
    if (fd < 0 || static_cast<size_t>(fd) >= g_files.size()) return nullptr;
    return g_files[fd].get();
}

int32_t OpenImpl(const char* path) {
    auto f = ape::file::OpenGameFile(path);
    return f ? Register(std::move(f)) : -1;
}
}  // namespace

// @func 0x00703790 snd::file::OpenRead
int32_t OpenRead(const char* path, int32_t* outFd) {
    int32_t fd = OpenImpl(path);
    *outFd = fd;
    return fd < 0 ? kErrOpen : 0;
}

// @func 0x00703958 snd::file::OpenStreamFile
int32_t OpenStreamFile(const char* path, int32_t* outFd) {
    int32_t fd = OpenImpl(path);
    *outFd = fd;
    return fd < 0 ? kErrOpen : 1;
}

// @func 0x007037F4 snd::file::Seek
int64_t Seek(int32_t fd, int64_t offset, int32_t whence) {
    if (whence < 0 || whence > 2) return kErrSeek;
    plat::File* f = Lookup(fd);
    if (!f || !f->Seek(offset, whence)) return kErrSeek;
    return f->Tell();
}

// @func 0x007038B0 snd::file::Read
int32_t Read(int32_t fd, void* dst, uint64_t bytes, uint32_t* outRead) {
    plat::File* f = Lookup(fd);
    if (!f) {
        if (outRead) *outRead = 0;
        return kErrRead;
    }
    size_t n = f->Read(dst, static_cast<size_t>(bytes));
    if (outRead) *outRead = static_cast<uint32_t>(n);
    return 0;
}

// Port helper (the capture writer used cellFsAioWrite directly): writes `bytes`, storing the
// count written in *outWritten when non-null. 0 or -1.
int32_t Write(int32_t fd, const void* src, uint64_t bytes, uint32_t* outWritten) {
    plat::File* f = Lookup(fd);
    const size_t n = f ? f->Write(src, static_cast<size_t>(bytes)) : 0;
    if (outWritten) *outWritten = static_cast<uint32_t>(n);
    return f && n == bytes ? 0 : -1;
}

// @func 0x0070391C snd::file::Close
// @func 0x00703C7C snd::file::Close
int32_t Close(int32_t fd) {
    std::lock_guard<std::mutex> lock(g_tableLock);
    if (fd < 0 || static_cast<size_t>(fd) >= g_files.size() || !g_files[fd]) return kErrClose;
    g_files[fd].reset();
    return 0;
}

// @func 0x00716E98 snd::file::CloseHandle
int32_t CloseHandle(const int32_t* fd) { return Close(*fd) == 0 ? 0 : -1; }

// AioInit and AioFinish (0x00716D88, 0x00716DC0) have no job on the PC, see
// docs/not_needed_on_pc.tsv.
int32_t AioInit(const char*) { return 0; }
int32_t AioFinish(const char*) { return 0; }

// @func 0x006F69A4 ValidateFileInterface
int32_t ValidateFileInterface(const FileInterface* fi) {
    if (!fi) return 0;
    const struct {
        bool present;
        const char* name;
    } kSlots[] = {
        {fi->open_0 != nullptr, "m_pFileOpen"},
        {fi->seek_8 != nullptr, "m_pFileSeek"},
        {fi->read_C != nullptr, "m_pFileRead"},
        {fi->close_10 != nullptr, "m_pFileClose"},
        {fi->asyncOpen_14 != nullptr, "m_pFileAsyncOpen"},
        {fi->asyncIsOpenComplete_18 != nullptr, "m_pFileAsyncIsOpenComplete"},
        {fi->asyncOpenBitstream_1C != nullptr, "m_pFileAsyncOpenBitstream"},
        {fi->asyncRead_20 != nullptr, "m_pFileAsyncRead"},
        {fi->asyncIsReadComplete_24 != nullptr, "m_pFileAsyncIsReadComplete"},
        {fi->asyncCloseBitstream_28 != nullptr, "m_pFileAsyncCloseBitstream"},
        {fi->asyncClose_2C != nullptr, "m_pFileAsyncClose"},
    };
    for (const auto& s : kSlots) {
        if (!s.present) {
            ErrorPrintf("ERROR SndFileInterface missing %s !\n", s.name);
            return -0x6E;
        }
    }
    return 0;
}

namespace {

// The library's own callbacks: plain descriptors, no deadlines or priorities. The request of
// an asynchronous file is its descriptor; the open itself completes at once.
int32_t DefaultOpen(const char* path, int32_t* fd, int32_t, int32_t, int32_t) { return OpenRead(path, fd); }
int64_t DefaultSeek(int32_t fd, int64_t offset, int32_t whence, int32_t) { return Seek(fd, offset, whence); }
int32_t DefaultRead(int32_t fd, void* dst, uint64_t size, uint32_t* got, int32_t, int32_t, int32_t) {
    return Read(fd, dst, size, got);
}
int32_t DefaultClose(int32_t fd, int32_t) { return Close(fd); }

int32_t DefaultAsyncOpen(const char* path, intptr_t* request, int32_t, int32_t, int32_t, int32_t) {
    int32_t fd = -1;
    const int32_t rc = OpenStreamFile(path, &fd);
    *request = fd;
    return rc;
}

// @func 0x007039C8 DefaultAsyncIsOpenComplete
int32_t DefaultAsyncIsOpenComplete(intptr_t, int32_t, int32_t) { return 1; }

// @func 0x007039D0 DefaultAsyncOpenBitstream
int32_t DefaultAsyncOpenBitstream(intptr_t, int32_t, int32_t) { return 0; }

// @func 0x007039D8 DefaultAsyncCloseBitstream
int32_t DefaultAsyncCloseBitstream(intptr_t, int32_t, int32_t) { return 0; }

int32_t DefaultAsyncRead(intptr_t request, void* buffer, uint32_t size, int64_t offset, int32_t, int32_t, int32_t,
                         int32_t file, int32_t slot) {
    return ms::FileAsyncRead(static_cast<int32_t>(request), buffer, size, offset, 0, 0, 0, file, slot);
}
int32_t DefaultAsyncIsReadComplete(intptr_t, int32_t, int32_t file, int32_t slot) {
    return ms::FileAsyncIsReadComplete(0, 0, file, slot);
}
int32_t DefaultAsyncClose(intptr_t request, int32_t, int32_t) { return Close(static_cast<int32_t>(request)); }

}  // namespace

// 0x011D8A98; the original fills it in StreamInitialize.
const FileInterface g_defaultFileInterface = {
    &DefaultOpen,
    nullptr,
    &DefaultSeek,
    &DefaultRead,
    &DefaultClose,
    &DefaultAsyncOpen,
    &DefaultAsyncIsOpenComplete,
    &DefaultAsyncOpenBitstream,
    &DefaultAsyncRead,
    &DefaultAsyncIsReadComplete,
    &DefaultAsyncCloseBitstream,
    &DefaultAsyncClose,
};
FileInterface g_userFileInterface{};     // 0x011D8AC8
const FileInterface* g_fileInterface = &g_defaultFileInterface;  // 0x00F8E948

// @func 0x006F6B30 SetFileInterface
void SetFileInterface(const FileInterface* fi) {
    synth::MySynthLock();
    if (!fi) {
        g_fileInterface = &g_defaultFileInterface;
    } else if (ValidateFileInterface(fi) >= 0) {
        g_userFileInterface = *fi;
        g_fileInterface = &g_userFileInterface;
    }
    synth::MySynthUnlock();
}

}  // namespace snd::file

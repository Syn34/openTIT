// openTIT - File access callbacks the sound library streams its files with
// (0x0044C10C-0x0044C374). The console routes them through FIOS; here they
// sit on plat::File. The asynchronous stream callbacks use the PC I/O
// scheduler (ape/file/Fios.h). Handles are small integers, 0 is never used.
#include "sly/game/AudioSystem.h"

#include "ape/core/ApeString.h"
#include "ape/file/Fios.h"
#include "middleware/audio/SndFile.h"
#include "ape/file/FileStream.h"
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
int32_t AudioFileOpen(const char* path, int32_t* handle, int32_t, int32_t, int32_t)
{
    char name[0x100];
    ape::StrNCopy(name, path, sizeof(name));
    name[sizeof(name) - 1] = '\0';
    std::unique_ptr<plat::File> file = ape::file::OpenGameFile(name);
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
// Returns the new position.
int64_t AudioFileSeek(int32_t handle, int64_t offset, int32_t whence, int32_t)
{
    int origin = 1;
    if (whence == 0)
        origin = 0;
    else if (whence == 2)
        origin = 2;
    std::lock_guard<std::mutex> guard(g_filesLock);
    plat::File* file = FindFile(handle);
    if (!file || !file->Seek(offset, origin))
        return kSeekFailed;
    return file->Tell();
}

// @func 0x0044C288 AudioFileRead
int32_t AudioFileRead(int32_t handle, void* buffer, uint64_t size, uint32_t* bytesRead, int32_t, int32_t, int32_t)
{
    if (bytesRead)
        *bytesRead = 0;
    std::lock_guard<std::mutex> guard(g_filesLock);
    plat::File* file = FindFile(handle);
    if (!file || file->Read(buffer, static_cast<size_t>(size)) != static_cast<size_t>(size))
        return kReadFailed;
    if (bytesRead)
        *bytesRead = static_cast<uint32_t>(size);
    return 0;
}

// @func 0x0044C374 AudioFileClose
int32_t AudioFileClose(int32_t handle, int32_t)
{
    std::lock_guard<std::mutex> guard(g_filesLock);
    return g_files.erase(handle) ? 0 : kCloseFailed;
}

// ---------------------------------------------------------------------------
// Asynchronous stream files (0x0044FF68-0x00450670), queued on the I/O
// scheduler.
// ---------------------------------------------------------------------------

// One file the library streams from (0x010B0BC8, 36 records of 0x48 bytes).
struct AudioAsyncFile {
    ape::fios::FileHandle* handle = nullptr;             // set when the open completes
    ape::fios::Op* open = nullptr;                       // pending open
    ape::fios::Op* reads[kAudioAsyncReads] = {};         // reads in flight
};

namespace {

AudioAsyncFile g_asyncFiles[kAudioAsyncFiles];

constexpr intptr_t kNoRequest = -1;
constexpr int kAsyncOpenFailed = -2;
constexpr int kAsyncReadFailed = -4;
constexpr int kAsyncCloseFailed = -5;

// The library's stream priorities (-2 .. -8) as scheduler priorities: the
// two most urgent classes (-3 and -6) first, then -2, everything else last.
int8_t SchedulerPriority(int32_t streamPriority)
{
    switch (static_cast<int8_t>(streamPriority)) {
    case -2: return 1;
    case -3: return 5;
    case -6: return 5;
    default: return 0;
    }
}

ape::fios::OpAttributes StreamAttributes(int32_t priority, uint32_t deadlineMs)
{
    ape::fios::OpAttributes attr;
    attr.priority = SchedulerPriority(priority);
    attr.deadline = ape::fios::DeadlineIn(deadlineMs);
    attr.opFlags = ape::fios::kOpFlag_SoundStream;
    return attr;
}

void DropOp(ape::fios::Op*& op)
{
    ape::fios::Scheduler::GetDefault()->DeleteOp(op);
    op = nullptr;
}

// The library's request value is the address of the file record.
AudioAsyncFile* RequestFile(intptr_t request)
{
    return request == kNoRequest ? nullptr : reinterpret_cast<AudioAsyncFile*>(request);
}

AudioAsyncFile* FileSlot(int32_t fileIndex)
{
    return (fileIndex >= 0 && fileIndex < kAudioAsyncFiles) ? &g_asyncFiles[fileIndex] : nullptr;
}

// @func 0x00450624 AudioAsyncCloseDone
// Completion callback of a close: nobody polls closes, so the operation
// frees itself.
int32_t AudioAsyncCloseDone(void*, ape::fios::Op* op, int32_t event)
{
    if (event != ape::fios::kOpEvent_Deleted)
        ape::fios::Scheduler::GetDefault()->DeleteOp(op);
    return 0;
}

} // namespace

// @func 0x0044FF68 AudioAsyncOpen
// A slot that still has an open pending is reset and the call fails.
int32_t AudioAsyncOpen(const char* path, intptr_t* request, int32_t deadlineMs, int32_t priority, int32_t,
                       int32_t fileIndex)
{
    *request = kNoRequest;
    AudioAsyncFile* slot = FileSlot(fileIndex);
    if (!slot)
        return kAsyncOpenFailed;
    if (slot->open) {
        DropOp(slot->open);
        return kAsyncOpenFailed;
    }
    const ape::fios::OpAttributes attr = StreamAttributes(priority, deadlineMs);
    slot->open = ape::fios::Scheduler::GetDefault()->OpenFile(&attr, path, ape::fios::kOpen_Read, &slot->handle);
    if (!slot->open)
        return kAsyncOpenFailed;
    *request = reinterpret_cast<intptr_t>(slot);
    return 0;
}

// @func 0x0045017C AudioAsyncIsOpenComplete
int32_t AudioAsyncIsOpenComplete(intptr_t, int32_t, int32_t fileIndex)
{
    AudioAsyncFile* slot = FileSlot(fileIndex);
    if (!slot || !slot->open)
        return 1;
    if (!slot->open->IsDone())
        return 0;
    DropOp(slot->open);
    return 1;
}

// @func 0x00450214 AudioAsyncOpenBitstream
// NOTE: the console forgets the busy read without deleting it; here it is
// deleted so that it cannot leak.
int32_t AudioAsyncOpenBitstream(intptr_t, int32_t, int32_t fileIndex)
{
    AudioAsyncFile* slot = FileSlot(fileIndex);
    if (!slot)
        return 0;
    for (ape::fios::Op*& read : slot->reads) {
        if (read) {
            DropOp(read);
            return kAsyncOpenFailed;
        }
    }
    return 0;
}

// @func 0x00450280 AudioAsyncRead
// A read slot that is still busy is reset and the call fails.
// 'request' names the file to read from and 'fileIndex' the channel the read is
// tracked for: the channels of a multichannel stream share one file.
int32_t AudioAsyncRead(intptr_t request, void* buffer, uint32_t size, int64_t offset, int32_t deadlineMs,
                       int32_t priority, int32_t, int32_t fileIndex, int32_t readIndex)
{
    AudioAsyncFile* slot = FileSlot(fileIndex);
    if (!slot || readIndex < 0 || readIndex >= kAudioAsyncReads)
        return kAsyncReadFailed;
    ape::fios::Op*& read = slot->reads[readIndex];
    if (read) {
        DropOp(read);
        return kAsyncReadFailed;
    }
    const ape::fios::OpAttributes attr = StreamAttributes(priority, deadlineMs);
    const AudioAsyncFile* file = RequestFile(request);
    read = ape::fios::Scheduler::GetDefault()->ReadFile(&attr, file ? file->handle : nullptr, buffer,
                                                        static_cast<uint64_t>(offset), size);
    return read ? 0 : kAsyncReadFailed;
}

// @func 0x004504AC AudioAsyncIsReadComplete
int32_t AudioAsyncIsReadComplete(intptr_t, int32_t, int32_t fileIndex, int32_t readIndex)
{
    AudioAsyncFile* slot = FileSlot(fileIndex);
    if (!slot || readIndex < 0 || readIndex >= kAudioAsyncReads)
        return 1;
    ape::fios::Op*& read = slot->reads[readIndex];
    if (!read)
        return 1;
    if (!read->IsDone())
        return 0;
    const bool complete = read->FulfilledSize() == read->RequestedSize();
    DropOp(read);
    return complete ? 1 : kAsyncReadFailed;
}

// @func 0x00450580 AudioAsyncCloseBitstream
int32_t AudioAsyncCloseBitstream(intptr_t, int32_t, int32_t fileIndex)
{
    if (AudioAsyncFile* slot = FileSlot(fileIndex)) {
        for (ape::fios::Op*& read : slot->reads)
            if (read)
                DropOp(read);
    }
    return 0;
}

// @func 0x00450670 AudioAsyncClose
int32_t AudioAsyncClose(intptr_t request, int32_t, int32_t)
{
    AudioAsyncFile* file = RequestFile(request);
    if (!file)
        return 0;
    if (file->open)
        DropOp(file->open);
    if (!file->handle)
        return 0;
    ape::fios::OpAttributes attr;
    attr.callback = &AudioAsyncCloseDone;
    int result = 0;
    if (!ape::fios::Scheduler::GetDefault()->CloseFile(&attr, file->handle))
        result = kAsyncCloseFailed;
    file->handle = nullptr;
    return result;
}

// Part of AudioInit (0x00448A4C): the game's file callbacks replace the
// library's own.
void InstallAudioFileInterface()
{
    snd::file::FileInterface fi{};
    fi.open_0 = &AudioFileOpen;
    fi.seek_8 = &AudioFileSeek;
    fi.read_C = &AudioFileRead;
    fi.close_10 = &AudioFileClose;
    fi.asyncOpen_14 = &AudioAsyncOpen;
    fi.asyncIsOpenComplete_18 = &AudioAsyncIsOpenComplete;
    fi.asyncOpenBitstream_1C = &AudioAsyncOpenBitstream;
    fi.asyncRead_20 = &AudioAsyncRead;
    fi.asyncIsReadComplete_24 = &AudioAsyncIsReadComplete;
    fi.asyncCloseBitstream_28 = &AudioAsyncCloseBitstream;
    fi.asyncClose_2C = &AudioAsyncClose;
    snd::file::SetFileInterface(&fi);
}

} // namespace audio
} // namespace sly

// openTIT - PC file I/O scheduler (stands in for Sony's FIOS).
//
// On PS3 a few game systems talk to FIOS directly instead of going through
// the engine's AsyncFile layer: the sound library's streaming callbacks
// (sly/game/AudioFileCallbacks.cpp) and the pre-order content mount
// (sly/game/ContentOverlay). They use a small part of the FIOS API:
//
//   * the default scheduler, which queues file operations and serves them by
//     priority and deadline;
//   * open / read / close operations that run in the background and are
//     polled (done flag, transferred size) and then deleted;
//   * media: the filesystem a path is resolved on, and overlays that
//     redirect a logical path prefix to another media.
//
// The PC scheduler is one worker thread over plat::File. Pending operations
// are served highest priority first, then earliest deadline, then in
// submission order. Error codes are the console's CELL_FIOS values (shared
// with ape/file/AsyncFile.h).
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>

namespace plat { class File; }

namespace ape::fios {

// Errors (CELL_FIOS_ERROR_*).
enum Error : uint32_t {
    kError_None       = 0,
    kError_InProgress = 0x80010701,
    kError_BadPath    = 0x80010705,
    kError_BadHandle  = 0x80010706,
    kError_BadParam   = 0x80010707,
    kError_Cancelled  = 0x80010708,
    kError_EOF        = 0x80010709,
    kError_NoMem      = 0x8001070A,
    kError_BadCallback = 0x8001070C,
    kError_NoPath     = 0x80010712,
};

// Open flags.
enum OpenFlags : uint32_t {
    kOpen_Read  = 0x1,
    kOpen_Write = 0x2,
};

class Op;

// Completion events passed to an operation's callback.
enum OpEvent : int32_t {
    kOpEvent_Completed = 1,
    kOpEvent_Deleted   = 2,
};
// Runs on the I/O thread once the operation finished. It may delete the
// operation (Scheduler::DeleteOp) from inside the call.
using OpCallback = int32_t (*)(void* context, Op* op, int32_t event);

// Per operation scheduling attributes (FIOS opattr_t).
struct OpAttributes {
    uint64_t deadline = 0;   // plat::GetSystemTimeUsec() time; 0 = none
    int8_t priority = 0;     // higher is served first
    OpCallback callback = nullptr;
    void* callbackContext = nullptr;
    uint32_t opFlags = 0;    // NOTE: hint bits, carried along unused
};

// Deadline `milliseconds` from now.
uint64_t DeadlineIn(uint64_t milliseconds);

// Allocation routed through the I/O library's allocator. `flags` and
// `alignment` follow the console call (alignment in bytes, >= 1).
void* Allocate(size_t size, uint32_t flags, size_t alignment);
void Free(void* memory);

class Media;
class Scheduler;

// Media event callback (FIOS mediacallback_t): `event` is a media event code,
// `param` its argument. Returns an error code.
using MediaCallback = int32_t (*)(void* context, Media* media, uint8_t event, void* param);

// Where paths are resolved. Media stack: a layer (cache, dearchiver,
// overlay) sits on top of the media below it; the top of a stack belongs to
// a scheduler. Live media are kept in the library's media list once mounted.
class Media {
public:
    explicit Media(const char* name = nullptr);
    virtual ~Media();
    Media(const Media&) = delete;
    Media& operator=(const Media&) = delete;

    // Opens `path` (relative to the media's root). Null if it does not exist.
    virtual std::unique_ptr<plat::File> Open(const std::string& path, uint32_t openFlags) = 0;
    // Brings the stack up from the bottom and adds this media to the media
    // list.
    virtual void Mount();

    const std::string& Name() const { return m_name; }
    Media* Lower() const { return m_lower; }
    Media* Upper() const { return m_upper; }

    // The scheduler that owns this stack: the first layer, going up, that has
    // one.
    Scheduler* GetScheduler() const;
    void SetScheduler(Scheduler* scheduler);

    // Installs the event callback; the previous one is returned through the
    // optional out pointers.
    void SetCallback(MediaCallback callback, void* context, MediaCallback* oldCallback = nullptr,
                     void** oldContext = nullptr);
    MediaCallback GetCallback(void** context) const;
    // Calls the callback; kError_BadCallback when none is installed.
    int32_t InvokeCallback(uint8_t event, void* param);

    // Media list.
    void Register();
    void Unregister();
    static Media* FirstRegistered();
    Media* NextRegistered() const;

protected:
    // Stacks `this` on `lower` (the FIOS mediafilter constructor).
    void AttachLower(Media* lower);
    void DetachLower();

private:
    std::string m_name;
    mutable std::mutex m_objectLock;          // "media.m_objectLock"
    Media* m_upper = nullptr;                 // +0x3C
    Media* m_lower = nullptr;                 // +0x40
    Scheduler* m_scheduler = nullptr;         // +0x44
    MediaCallback m_callback = nullptr;       // +0x5C
    void* m_callbackContext = nullptr;        // +0x60
};

// A media layer that forwards to the media below it unless it overrides an
// operation (FIOS mediafilter).
class MediaLayer : public Media {
public:
    MediaLayer(const char* name, Media* lower);
    ~MediaLayer() override;
    std::unique_ptr<plat::File> Open(const std::string& path, uint32_t openFlags) override;
};

// Files of the platform file system under a root directory (the console's
// cellFs media, constructed on a mount path).
class HostMedia : public Media {
public:
    explicit HostMedia(const char* root);
    std::unique_ptr<plat::File> Open(const std::string& path, uint32_t openFlags) override;
    const std::string& Root() const { return m_root; }

private:
    std::string m_root;
};

class FileHandle;
class Op;
class Scheduler;

// An open file. Owned by the scheduler from a successful open until its
// close completes.
class FileHandle {
public:
    const std::string& Path() const { return m_path; }
    uint64_t Size() const;

private:
    friend class Scheduler;
    std::string m_path;
    std::unique_ptr<plat::File> m_file;
};

// A queued operation. Callers poll it and hand it back with DeleteOp.
class Op {
public:
    bool IsDone() const;
    uint32_t Error() const;
    // Bytes asked for by a read (0 for other operations).
    uint64_t RequestedSize() const { return m_requested; }
    // Bytes transferred so far.
    uint64_t FulfilledSize() const;

private:
    friend class Scheduler;
    enum class Kind { Open, Read, Close, Task };
    Op() = default;

    Kind m_kind = Kind::Open;
    OpAttributes m_attr;
    uint64_t m_sequence = 0;
    // Open
    std::string m_path;
    uint32_t m_openFlags = 0;
    FileHandle** m_outHandle = nullptr;
    // Read / close
    FileHandle* m_handle = nullptr;
    void* m_dst = nullptr;
    uint64_t m_offset = 0;
    uint64_t m_requested = 0;
    // Task
    std::function<uint32_t()> m_task;
    // State (guarded by the scheduler lock)
    bool m_done = false;
    bool m_cancelled = false;
    bool m_deleteRequested = false;   // DeleteOp from inside its own callback
    uint32_t m_error = kError_InProgress;
    uint64_t m_fulfilled = 0;
};

class Scheduler {
public:
    // The scheduler every game system uses (created on first use).
    static Scheduler* GetDefault();

    ~Scheduler();

    // Queue an open of `path`. On completion *outHandle receives the file
    // (or null). Returns the operation (never null).
    Op* OpenFile(const OpAttributes* attr, const char* path, uint32_t openFlags, FileHandle** outHandle);
    // Queue a read of `size` bytes at `offset` into `dst`.
    Op* ReadFile(const OpAttributes* attr, FileHandle* handle, void* dst, uint64_t offset, uint64_t size);
    // Queue a close; the handle is gone once the operation completes.
    Op* CloseFile(const OpAttributes* attr, FileHandle* handle);
    // Waits until `op` is not running any more (cancelling it if it has not
    // started) and frees it.
    void DeleteOp(Op* op);
    // Blocks until `op` is done.
    void WaitOp(Op* op);
    // Queues a custom operation: `task` runs on the I/O thread in the same
    // priority / deadline order as file operations and returns the op's
    // error code. Used by the engine's AsyncFile device (ape/file/AsyncFile),
    // whose commands are FIOS operations on the console.
    Op* RunTask(const OpAttributes* attr, std::function<uint32_t()> task);
    // True on the scheduler's I/O thread (inside an operation or callback).
    bool IsIoThread() const;
    // Opens `path` the way an open operation does (overlays first, newest
    // first, then the default media), synchronously.
    std::unique_ptr<plat::File> Resolve(const std::string& path, uint32_t openFlags);

    // Puts a RAM block cache of `blockCount` blocks of `blockSize` bytes in
    // front of reads (the console's scheduler cache); 0 blocks removes it.
    // Reads with OpAttributes::opFlags kOpFlag_NoCache bypass it.
    void SetCache(uint32_t blockSize, int blockCount);

    // Overlays: paths below `logicalPath` are looked up on `media` under
    // `physicalPath` first (newest overlay first), then on the default
    // media. Returns kError_None and stores the overlay's id.
    uint32_t AddOverlay(const char* logicalPath, Media* media, const char* physicalPath, int32_t* outId);
    uint32_t RemoveOverlay(int32_t id);

    // Internal state; defined in Fios.cpp.
    struct State;

private:
    friend class Op;
    Scheduler();
    static bool ServeBefore(const Op* a, const Op* b);
    Op* Submit(Op* op, const OpAttributes* attr);
    void Run();
    void Execute(Op* op);

    std::unique_ptr<State> m_state;
};

} // namespace ape::fios

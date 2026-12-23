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

#include "ape/file/FiosPlatform.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace plat { class File; }

namespace ape::fios {

// Errors (CELL_FIOS_ERROR_*).
enum Error : uint32_t {
    kError_None       = 0,
    kError_InProgress = 0x80010701,
    kError_Timeout    = 0x80010704,
    kError_BadPath    = 0x80010705,
    kError_BadHandle  = 0x80010706,
    kError_BadParam   = 0x80010707,
    kError_Cancelled  = 0x80010708,
    kError_EOF        = 0x80010709,
    kError_NoMem      = 0x8001070A,
    kError_BadOffset  = 0x8001070B,
    kError_BadCallback = 0x8001070C,
    kError_Access     = 0x8001070E,
    kError_Decompression = 0x8001070F,
    kError_ReadOnly   = 0x80010710,   // write to a handle not opened for writing
    kError_NoPath     = 0x80010712,
};

// Open flags.
enum OpenFlags : uint32_t {
    kOpen_Read  = 0x1,
    kOpen_Write = 0x2,
    // The caller reads the data in place (the console's special loads of
    // SPU / PRX images): a file inside an archive must be stored as is.
    kOpen_Direct = 0x100,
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

// An allocator object a scheduler can be given (the console's
// fios::allocator); schedulers without one use the library default, which
// routes to Allocate / Free above.
class Allocator {
public:
    virtual ~Allocator() = default;
    virtual void* Allocate(size_t size, uint32_t flags, size_t alignment) { return fios::Allocate(size, flags, alignment); }
    virtual void Free(void* memory, uint32_t flags, size_t alignment)
    {
        (void)flags;
        (void)alignment;
        fios::Free(memory);
    }
};
Allocator& DefaultAllocator();

// A fixed-size path record: an id / handle word followed by a 256-byte
// path (the console embeds these in its cache index and archive records).
struct PathRecord {
    static constexpr size_t kPathCapacity = 256;
    int32_t id = 0;
    char path[kPathCapacity] = {};
    // Copies `source` into the record, truncated and terminated.
    void SetPath(const char* source);
};

class Media;
class Scheduler;

// File / directory information a stat request returns (FIOS stat_t).
struct StatInfo {
    uint64_t size = 0;
    uint64_t modifiedTime = 0;   // seconds since the epoch
    bool isDirectory = false;
    bool readOnly = false;
};

// One directory entry (FIOS direntry_t).
struct DirEntry {
    std::string name;
    uint64_t size = 0;
    bool isDirectory = false;
};

// What a media tells the scheduler it is given to (FIOS mediainfo_t). Layers add to what the
// media below them answered.
struct MediaInfo {
    uint32_t sectorSize = 512;
    uint32_t layers = 0;          // media in the stack
    bool available = false;
};
// First guesses of the scheduler's service-time model, in microseconds.
struct ServiceTimes {
    double perOp = 0.0, perPath = 0.0, perKiB = 0.0;
};

// Commands a media serves, numbered as the operations they come from (OpKind).
enum class MediaCommand : uint8_t {
    Init = 0, InitTimes = 1, PathToBlocks = 4, ReadDir = 5, Stat = 8, Open = 9, Read = 10, Write = 11, Sync = 12,
    Close = 13, CreateDir = 14, Unlink = 15, Prefetch = 17,
};

// One request to a media (FIOS mediarequest_t): the command, what it works on and where the
// answer goes. Only the fields of its command are used.
struct MediaRequest {
    static constexpr uint32_t kFlag_Immediate = 1;   // goes straight to the bottom of the stack

    MediaCommand command = MediaCommand::Init;
    uint32_t flags = 0;
    uint32_t error = 0x80010701;                     // kError_InProgress until it is served
    std::string path;
    uint32_t openFlags = 0;
    std::unique_ptr<plat::File>* outFile = nullptr;  // Open
    int32_t fd = -1;                                 // Read, Write, Sync, Close: record of the bottom media
    void* buffer = nullptr;
    const void* source = nullptr;
    uint64_t offset = 0, length = 0;                 // ReadDir: `offset` is the entry index
    uint64_t transferred = 0;
    StatInfo* outStat = nullptr;
    DirEntry* outEntry = nullptr;
    MediaInfo* info = nullptr;
    ServiceTimes* times = nullptr;
};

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
    // The other media requests the scheduler issues (MEDIA_STAT,
    // MEDIA_GETDIRENTRIES, MEDIA_CREATEDIR, MEDIA_UNLINK). The defaults: stat
    // by opening the file, everything else kError_BadPath.
    virtual uint32_t Stat(const std::string& path, StatInfo& out);
    virtual uint32_t ReadDirEntry(const std::string& path, uint32_t index, DirEntry& out);
    virtual uint32_t MakeDirectory(const std::string& path);
    virtual uint32_t Unlink(const std::string& path);
    // Serves one request and returns its error (also left in the request). The default hands
    // it to the methods above.
    virtual uint32_t Execute(MediaRequest& request);
    // The same, past the layers that would only pass it on.
    virtual uint32_t ExecuteImmediate(MediaRequest& request);
    // Brings the stack up from the bottom and adds this media to the media
    // list.
    virtual void Mount();
    // Name of memory purpose `purpose` (the allocation label a layer uses
    // for its buffers); null when no layer of the stack knows it.
    virtual const char* MemoryPurposeName(uint32_t purpose) const;
    // Whether the media can serve requests now (the device or root is
    // present). Media without a device of their own are always available.
    virtual bool IsAvailable() const;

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

    // Null-safe check that `media` is a live media object.
    static bool IsValid(const Media* media);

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
    platform::Object m_stamp;                 // "FIOS" at +0x04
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
    uint32_t Stat(const std::string& path, StatInfo& out) override;
    uint32_t ReadDirEntry(const std::string& path, uint32_t index, DirEntry& out) override;
    uint32_t MakeDirectory(const std::string& path) override;
    uint32_t Unlink(const std::string& path) override;
    const char* MemoryPurposeName(uint32_t purpose) const override;
    bool IsAvailable() const override;
};

// Asks `media` what it is (kError_BadPath when its device is not there) and mounts it.
uint32_t InitMedia(Media* media, MediaInfo* info);
// The first service times of `media` for the scheduler's estimates.
uint32_t QueryServiceTimes(Media* media, ServiceTimes* times);

namespace hostmedia { struct MediaState; }

// Files of the platform file system under a root directory (the console's
// cellFs media, constructed on a mount path). Everything goes through Execute.
class HostMedia : public Media {
public:
    explicit HostMedia(const char* root);
    ~HostMedia() override;
    std::unique_ptr<plat::File> Open(const std::string& path, uint32_t openFlags) override;
    uint32_t Stat(const std::string& path, StatInfo& out) override;
    uint32_t ReadDirEntry(const std::string& path, uint32_t index, DirEntry& out) override;
    uint32_t MakeDirectory(const std::string& path) override;
    uint32_t Unlink(const std::string& path) override;
    uint32_t Execute(MediaRequest& request) override;
    bool IsAvailable() const override;
    const std::string& Root() const { return m_root; }

private:
    std::string m_root;
    std::unique_ptr<hostmedia::MediaState> m_media;
};

// Host file system access shared by the media (paths already host paths).
uint32_t StatHostPath(const std::string& hostPath, StatInfo& out);
uint32_t ReadHostDirEntry(const std::string& hostPath, uint32_t index, DirEntry& out);
uint32_t CreateHostDirectory(const std::string& hostPath);
uint32_t UnlinkHostPath(const std::string& hostPath);

class FileHandle;
class Op;
class Scheduler;
class OverlayLayer;

// Operation kinds, numbered as the console's op commands (the trace names
// them INIT..LOADPRX). Task is the PC's own custom operation.
enum class OpKind : uint8_t {
    Init, InitUnk, Term, MediaState, PathToBlocks, ReadDir, ReadBlocks, WriteBlocks, Stat, Open, Read, Write,
    Sync, Close, CreateDir, Unlink, Resolve, Prefetch, LoadSpu, LoadPrx,
    Task = 0xFF,
};

// Op flags (OpAttributes::opFlags). Bits outside kOpFlag_ValidMask are
// rejected with kError_BadParam.
enum OpFlags : uint32_t {
    kOpFlag_Immediate   = 0x0001,   // serve without queueing behind other ops
    kOpFlag_NoCache     = 0x0002,   // bypass the RAM block cache
    kOpFlag_Overlay     = 0x0080,   // issued by an overlay on behalf of another scheduler
    kOpFlag_DontPrefetch = 0x0800,
    kOpFlag_SoundStream = 0x4000,   // PC only: a sound stream's read, served beside the others
    kOpFlag_ValidMask   = 0x78FF,   // 0x38FF on the console
};

// An open file. Owned by the scheduler from a successful open until its
// close completes (FIOS filehandle). Handles are recycled through the
// scheduler's free list.
class FileHandle {
public:
    FileHandle() = default;
    explicit FileHandle(Scheduler* owner);
    ~FileHandle();
    FileHandle(const FileHandle&) = delete;
    FileHandle& operator=(const FileHandle&) = delete;
    const std::string& Path() const { return m_path; }
    uint64_t Size() const;
    uint32_t OpenFlags() const { return m_openFlags; }
    Scheduler* Owner() const { return m_owner; }
    static bool IsValid(const FileHandle* handle);
    // Moves the handle's file position (whence 0 set, 1 current, 2 end) and stores the
    // position (also on failure) in `newOffset` when given. kError_BadHandle for a dead
    // handle, kError_BadParam for another whence, kError_BadOffset for a position outside
    // 0..size.
    uint32_t Seek(int64_t offset, int whence, int64_t* newOffset);
    int64_t Offset() const;

private:
    friend class Scheduler;
    mutable std::mutex m_positionLock;
    int64_t m_offset = 0;
    std::string m_path;
    uint32_t m_openFlags = 0;
    Scheduler* m_owner = nullptr;
    bool m_prefetch = false;      // opened by PrefetchFile: closed once its read is done
    uint32_t m_inFlight = 0;
    platform::Object m_stamp;      // ops on this handle being served now (a close waits for 0)
    std::unique_ptr<plat::File> m_file;
};

// A queued operation. Callers poll it and hand it back with DeleteOp.
class Op {
public:
    bool IsDone() const;
    uint32_t Error() const;
    OpKind Kind() const { return m_kind; }
    uint32_t Id() const { return m_id; }
    // Bytes asked for by a read (0 for other operations).
    uint64_t RequestedSize() const { return m_requested; }
    // Bytes transferred so far.
    uint64_t FulfilledSize() const;
    static bool IsValid(const Op* op);

private:
    friend class Scheduler;
    Op() = default;
    explicit Op(Scheduler* owner);
    void Reset();

    OpKind m_kind = OpKind::Open;
    uint32_t m_id = 0;
    OpAttributes m_attr;
    uint64_t m_sequence = 0;
    Scheduler* m_scheduler = nullptr;
    // Path ops (open, stat, readdir, createdir, unlink, resolve, path read/write)
    std::string m_path;
    uint32_t m_openFlags = 0;
    FileHandle** m_outHandle = nullptr;
    // Handle / data ops
    FileHandle* m_handle = nullptr;
    void* m_dst = nullptr;
    const void* m_src = nullptr;
    uint64_t m_offset = 0;
    uint64_t m_requested = 0;
    // Results
    StatInfo* m_outStat = nullptr;
    DirEntry* m_outEntry = nullptr;
    std::string* m_outPath = nullptr;
    // Task
    std::function<uint32_t()> m_task;
    // State (guarded by the scheduler lock)
    bool m_done = false;
    bool m_cancelled = false;
    bool m_cancelRequested = false;
    bool m_deleteRequested = false;   // DeleteOp from inside its own callback
    bool m_inCallback = false;
    std::thread::id m_callbackThread;
    uint32_t m_error = kError_InProgress;
    uint64_t m_fulfilled = 0;
    // Bytes of a queued read already copied from another read of the same
    // range: at the front and at the end of the request.
    uint64_t m_sharedFront = 0;
    uint64_t m_sharedBack = 0;
    platform::Object m_stamp;
};

class Scheduler {
public:
    // The scheduler every game system uses (created on first use).
    static Scheduler* GetDefault();
    // Makes `scheduler` the default (null clears the slot, so the next
    // GetDefault brings up the built-in one).
    static void SetDefault(Scheduler* scheduler);
    // The scheduler of `media`'s stack, created on first use
    // (fios::scheduler::createSchedulerForMedia). Null before FIOSInit.
    static Scheduler* CreateForMedia(Media* media);
    // Tears down a scheduler made by CreateForMedia.
    static void Destroy(Scheduler* scheduler);
    // Null-safe check that `scheduler` is a live scheduler.
    static bool IsValid(const Scheduler* scheduler);

    ~Scheduler();

    // Queue an open of `path`. On completion *outHandle receives the file
    // (or null). Returns the operation (never null).
    Op* OpenFile(const OpAttributes* attr, const char* path, uint32_t openFlags, FileHandle** outHandle);
    // Queue a read of `size` bytes at `offset` into `dst`.
    Op* ReadFile(const OpAttributes* attr, FileHandle* handle, void* dst, uint64_t offset, uint64_t size);
    // Queue a close; the handle is gone once the operation completes.
    Op* CloseFile(const OpAttributes* attr, FileHandle* handle);
    // Moves the file position of a handle this scheduler opened (see FileHandle::Seek);
    // kError_BadHandle for a dead handle or one of another scheduler.
    uint32_t SeekFile(const OpAttributes* attr, FileHandle* handle, int64_t offset, int whence, int64_t* newOffset);
    // Path operations: each opens, works on and closes `path` itself.
    Op* ReadFile(const OpAttributes* attr, const char* path, void* dst, uint64_t offset, uint64_t size);
    Op* WriteFile(const OpAttributes* attr, const char* path, const void* src, uint64_t offset, uint64_t size);
    // Writes to an open handle; an offset of -1 writes at the handle's file position
    // (which then moves past the data).
    Op* WriteFile(const OpAttributes* attr, FileHandle* handle, const void* src, int64_t offset, int64_t size);
    Op* StatFile(const OpAttributes* attr, const char* path, StatInfo* outStat);
    Op* ReadDirectory(const OpAttributes* attr, const char* path, uint64_t index, DirEntry* outEntry);
    Op* MakeDirectory(const OpAttributes* attr, const char* path);
    Op* UnlinkFile(const OpAttributes* attr, const char* path);
    // Where `path` is served from once overlays are applied ("<media>:<path>").
    Op* ResolvePath(const OpAttributes* attr, const char* path, std::string* outResolved);
    // Flushes a handle's pending writes (the PC writes through, so it only
    // checks the handle).
    Op* SyncFile(const OpAttributes* attr, FileHandle* handle);
    // Reads [offset, offset + size) of `path` at the lowest priority so it
    // is in the block cache when asked for (size 0 = to the end).
    Op* PrefetchFile(const OpAttributes* attr, const char* path, uint64_t offset, uint64_t size);
    // Waits until `op` is not running any more (cancelling it if it has not
    // started) and frees it.
    void DeleteOp(Op* op);
    // Asks a queued operation to finish with kError_Cancelled. A close is
    // only cancelled when `includeClose` is set (the console's cancelOp
    // leaves closes alone so handles are never leaked).
    void CancelOp(Op* op, bool includeClose = false);
    // Blocks until `op` is done.
    void WaitOp(Op* op);
    // Waits for `op`, deletes it and returns its error; the bytes it
    // transferred go to `outFulfilled` when given.
    uint32_t WaitAndDelete(Op* op, uint64_t* outFulfilled = nullptr);
    // Waits until all `count` ops are done or `timeoutUsec` passed (0 = no
    // limit). Returns the first error among them, kError_Timeout when time
    // ran out, kError_NoMem for an empty list.
    uint32_t WaitOps(Op* const* ops, uint32_t count, uint64_t timeoutUsec = 0);
    // Queues a custom operation: `task` runs on the I/O thread in the same
    // priority / deadline order as file operations and returns the op's
    // error code. Used by the engine's AsyncFile device (ape/file/AsyncFile),
    // whose commands are FIOS operations on the console.
    Op* RunTask(const OpAttributes* attr, std::function<uint32_t()> task);
    // True on the scheduler's I/O thread (inside an operation or callback).
    bool IsIoThread() const;
    // No operation allocated and not yet deleted.
    bool IsIdle() const;
    // Operations / handles alive now and at most so far.
    uint32_t ActiveOpCount() const;
    uint32_t PeakOpCount() const;
    uint32_t PeakHandleCount() const;
    // Opens `path` the way an open operation does (overlays first, newest
    // first, then the scheduler's media), synchronously.
    std::unique_ptr<plat::File> Resolve(const std::string& path, uint32_t openFlags);
    // The top of this scheduler's media stack.
    Media* GetMedia() const;

    // Puts a RAM block cache of `blockCount` blocks of `blockSize` bytes in
    // front of reads (the console's scheduler cache); 0 blocks removes it.
    // Reads with OpAttributes::opFlags kOpFlag_NoCache bypass it.
    void SetCache(uint32_t blockSize, int blockCount);
    // Puts a disk block cache (the console's HDD cache) in host directory
    // `directory` in front of reads; an empty directory removes it. Blocks
    // persist between runs. Takes precedence over the RAM cache.
    void SetDiskCache(const char* directory, uint32_t blockSize, int blockCount);

    // Overlays: paths below `logicalPath` are looked up on `media` under
    // `physicalPath` first (newest overlay first), then on the default
    // media. Returns kError_None and stores the overlay's id.
    uint32_t AddOverlay(const char* logicalPath, Media* media, const char* physicalPath, int32_t* outId);
    uint32_t RemoveOverlay(int32_t id);

    // The allocator for this scheduler's memory (DefaultAllocator() when
    // none was given).
    Allocator* GetAllocator() const;
    void SetAllocator(Allocator* allocator);

    // Internal state; defined in FiosScheduler.cpp.
    struct State;
    struct IoSlot;

private:
    friend class Op;
    explicit Scheduler(Media* media);
    static bool ServeBefore(const Op* a, const Op* b);
    // Counts the finished ops of `ops` and records the first error among
    // them (scheduler lock held).
    static void ScanOps(Op* const* ops, uint32_t count, uint32_t& done, uint32_t& firstError);
    Op* AllocateOp(const OpAttributes* attr);
    Op* Submit(Op* op);
    Op* CompleteUnexecuted(Op* op);
    void Complete(Op* op);
    void ReleaseOp(Op* op);
    FileHandle* AllocateHandle(const std::string& path, uint32_t openFlags);
    void ReleaseHandle(FileHandle* handle);
    static bool ShareReadData(const Op* source, Op* target);
    // Service-time model (see FiosScheduler.cpp).
    static void ModelInputs(const Op* op, double* inputs);
    uint64_t EstimateServiceUsec(const Op* op) const;
    void LearnServiceTime(const Op* op, uint64_t measuredUsec);
    // Simulates serving `op` from `startUsec`: returns its finish time and,
    // when it misses its deadline, records its priority in
    // worstMissed / missCount (highest priority missed, how many at it).
    uint64_t SimulateOp(const Op* op, uint64_t startUsec, int8_t& worstMissed, uint32_t& missCount) const;
    // Queues `op` where it causes the fewest (highest priority) deadline
    // misses. Called with the lock held.
    void InsertOp(Op* op);
    // Completes every queued op as cancelled (shutdown).
    void CancelQueuedOps();
    // Completes each op of `ops` as cancelled.
    void CancelOpList(std::vector<Op*>& ops);
    // Reorders the queue against the clock (lock held): ops whose cancel was
    // requested are taken out into `cancelled`, and the op placed worst for
    // the deadlines is queued again where it does least harm.
    void RescheduleQueue(std::vector<Op*>& cancelled);
    // True when a read can be served entirely from the disk cache.
    bool IsOpCached(const Op* op) const;
    // Hands queued ops to idle I/O slots (lock held). True when one started.
    bool DispatchOps();
    // Gives `op` (already off the queue) to `slot` (lock held).
    void StartOp(Op* op, IoSlot& slot);
    // An I/O slot's thread: serves the ops the dispatcher gives it.
    void IoSlotMain(IoSlot& slot);
    static void IoSlotEntry(IoSlot* slot, Scheduler* scheduler);
    static void DispatcherEntry(Scheduler* scheduler);
    // Runs one op on the calling slot thread and completes it.
    void ServeOp(Op* op);
    // Last step of every op: a cancelled close still releases its handle,
    // and the completion is traced (`path`: the op's path before it ran).
    void RetireOp(Op* op, const std::string& path);
    bool HasWork() const;
    void Run();
    void Execute(Op* op);

    platform::Object m_stamp;
    std::unique_ptr<State> m_state;
};

} // namespace ape::fios

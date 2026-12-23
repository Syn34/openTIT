// openTIT - FIOS scheduler on the PC. See Fios.h.
//
// Each scheduler owns one media stack (an overlay layer on top of the media
// it was created for), an I/O thread that serves the operation queue, and
// the console's bookkeeping: recycled operations and file handles with live
// and peak counts, a serial number per operation, completion that wakes
// waiters and runs the op's callback, cancellation, and reads that are
// served from another read of the same file range.
#include <cassert>
#include "ape/file/Fios.h"

#include "ape/file/FiosCache.h"
#include "ape/file/FiosDearchiver.h"
#include "ape/file/FiosDiskCache.h"
#include "ape/file/FiosOverlay.h"
#include "ape/file/FiosPlatform.h"
#include "ape/file/FiosStatics.h"
#include "ape/file/FiosTrace.h"
#include "platform/Platform.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

namespace ape::fios {

namespace {

constexpr size_t kMaxPathLength = 1024;          // FIOS path limit
constexpr int8_t kPrefetchPriority = -128;       // prefetches yield to everything
constexpr size_t kPrefetchChunk = 64 * 1024;
// Deadline given to an op queued without one: far enough away that it never
// pushes anything else out (the console uses 300 s).
constexpr uint64_t kNoDeadlineUsec = 300ull * 1000 * 1000;

// Service-time model variables: a fixed cost per operation, a cost per path
// lookup (open/stat/... and path reads) and a cost per KiB transferred.
enum ModelVariable { kVar_Op, kVar_Path, kVar_KiB, kVar_Count };
const char* const kVariableNames[kVar_Count] = { "op", "path", "kib" };

// Serial numbers of operations, shared by every scheduler.
std::atomic<uint32_t> s_nextOpId{0};

bool IsPathOp(OpKind kind)
{
    switch (kind) {
    case OpKind::ReadDir: case OpKind::Stat: case OpKind::Open: case OpKind::CreateDir: case OpKind::Unlink:
    case OpKind::Resolve: case OpKind::Prefetch:
        return true;
    default:
        return false;
    }
}

bool IsReadOp(OpKind kind) { return kind == OpKind::Read || kind == OpKind::ReadBlocks; }

} // namespace

// @func 0x0060D760 fios::filehandle::filehandle
FileHandle::FileHandle(Scheduler* owner) : m_owner(owner) {}

// @func 0x005FCB70 fios::scheduler::fileSeekSync
uint32_t Scheduler::SeekFile(const OpAttributes* attr, FileHandle* handle, int64_t offset, int whence,
                             int64_t* newOffset)
{
    (void)attr;  // a seek is immediate: the attributes are not used
    if (!FileHandle::IsValid(handle) || handle->m_owner != this)
        return kError_BadHandle;
    return handle->Seek(offset, whence, newOffset);
}

// @func 0x0060D830 fios::filehandle::seek
uint32_t FileHandle::Seek(int64_t offset, int whence, int64_t* newOffset)
{
    if (!IsValid(this) || !Scheduler::IsValid(m_owner))
        return kError_BadHandle;
    std::lock_guard<std::mutex> guard(m_positionLock);
    const int64_t size = int64_t(Size());
    uint32_t error = kError_None;
    int64_t target = offset;
    switch (whence) {
    case 0: break;
    case 1: target = m_offset + offset; break;
    case 2: target = size + offset; break;
    default: error = kError_BadParam; break;
    }
    if (target < 0 || target > size)
        error = kError_BadOffset;
    else if (error == kError_None)
        m_offset = target;
    if (newOffset)
        *newOffset = m_offset;
    return error;
}

int64_t FileHandle::Offset() const
{
    std::lock_guard<std::mutex> guard(m_positionLock);
    return m_offset;
}

uint64_t FileHandle::Size() const
{
    return m_file ? uint64_t(std::max<int64_t>(0, m_file->Size())) : 0;
}

// A fresh op of `owner` (the console also stamps the "FIOSobj " signature here).
// @func 0x005F8808 fios::op::op
Op::Op(Scheduler* owner) : m_scheduler(owner) {}

// Clears a recycled op back to its initial state (the owner is set again by the
// allocator).
// @func 0x005F876C fios::op::reset
void Op::Reset()
{
    *this = Op();
}

// ---------------------------------------------------------------------------
// State
// ---------------------------------------------------------------------------

// Number of I/O slots: ops served at the same time. One slot is kept for
// reads the disk cache can serve, so cache hits are not stuck behind a slow
// media read. The PC adds one for the sound streams: a level load queues
// urgent reads without a pause, and the music would run dry behind them.
constexpr int kIoSlotCount = 3;
constexpr int kCacheSlot = 1;
constexpr int kStreamSlot = 2;
// How far down the queue the cache slot looks for a cached read.
constexpr int kCacheLookahead = 16;

struct Scheduler::IoSlot {
    int index = 0;
    Op* op = nullptr;                  // being served (guarded by the scheduler lock)
    std::condition_variable start;     // an op was handed over / shutting down
    std::thread thread;
};

struct Scheduler::State {
    std::unique_ptr<Media> ownedMedia;          // the platform media of the default scheduler
    Media* media = nullptr;                     // the media this scheduler was made for
    std::unique_ptr<DearchiverLayer> dearchiver;   // files inside mounted archives
    std::unique_ptr<OverlayLayer> overlay;      // top of the stack

    mutable std::mutex lock;
    std::condition_variable wake;      // work queued / shutting down
    std::condition_variable finished;  // an operation completed
    std::vector<Op*> queue;
    uint64_t nextSequence = 0;
    bool accepting = true;             // false once shutdown started
    bool quit = false;
    std::thread worker;                // the dispatcher (threadMain)
    IoSlot slots[kIoSlotCount];
    // Serialises cache access between the slots; the dispatcher only
    // try-locks it.
    mutable std::mutex cacheLock;
    Allocator* allocator = nullptr;

    // Recycled operations and handles, live and peak counts.
    std::vector<Op*> freeOps;
    uint32_t activeOps = 0;
    uint32_t peakOps = 0;
    std::vector<FileHandle*> freeHandles;
    std::vector<FileHandle*> openHandles;
    uint32_t peakHandles = 0;

    std::shared_ptr<cache::BlockCache> cache;   // replaced only on the I/O thread
    std::shared_ptr<cache::DiskCache> diskCache;   // likewise

    // Service-time model (microseconds per unit of each variable), learnt
    // from measured operations.
    double weights[kVar_Count] = { 200.0, 2000.0, 30.0 };
    uint32_t samples = 0;
    uint64_t maxErrorUsec = 0;     // "Emax"
    uint32_t completedOps = 0;
    uint32_t completedByOverlap = 0;
};

void Scheduler::ModelInputs(const Op* op, double* x)
{
    x[kVar_Op] = 1.0;
    x[kVar_Path] = (IsPathOp(op->m_kind) || (!op->m_path.empty() && !op->m_handle)) ? 1.0 : 0.0;
    const uint64_t bytes = op->m_requested > op->m_sharedFront + op->m_sharedBack
                               ? op->m_requested - op->m_sharedFront - op->m_sharedBack
                               : 0;
    x[kVar_KiB] = double(bytes) / 1024.0;
}

uint64_t Scheduler::EstimateServiceUsec(const Op* op) const
{
    // Data ops with nothing left to transfer cost nothing.
    if ((IsReadOp(op->m_kind) || op->m_kind == OpKind::Write || op->m_kind == OpKind::WriteBlocks ||
         op->m_kind == OpKind::Prefetch) &&
        op->m_requested == 0 && op->m_path.empty())
        return 0;
    double x[kVar_Count];
    ModelInputs(op, x);
    double total = 0.0;
    for (int i = 0; i < kVar_Count; ++i)
        total += x[i] * m_state->weights[i];
    return uint64_t(std::max(0.0, total));
}

// @func 0x005FC920 fios::scheduler::updateEstimator
// The prediction error, damped by 10, is shared out over the variables in
// proportion to how much each contributed; weights never go negative. After
// the first 1000 samples the largest error is kept for the statistics.
void Scheduler::LearnServiceTime(const Op* op, uint64_t measuredUsec)
{
    std::lock_guard<std::mutex> guard(m_state->lock);
    ++m_state->samples;
    double x[kVar_Count];
    ModelInputs(op, x);
    double predicted = 0.0, inputs = 0.0;
    for (int i = 0; i < kVar_Count; ++i) {
        predicted += x[i] * m_state->weights[i];
        inputs += x[i];
    }
    if (inputs <= 0.0)
        return;
    const double error = (double(measuredUsec) - predicted) / 10.0;
    for (int i = 0; i < kVar_Count; ++i)
        m_state->weights[i] = std::max(0.0, m_state->weights[i] + error * x[i] / inputs);
    if (m_state->samples > 1000)
        m_state->maxErrorUsec = std::max(m_state->maxErrorUsec, uint64_t(std::fabs(error)));
}

// @func 0x005FCF84 fios::scheduler::simulateOp
uint64_t Scheduler::SimulateOp(const Op* op, uint64_t startUsec, int8_t& worstMissed, uint32_t& missCount) const
{
    const uint64_t finish = startUsec + EstimateServiceUsec(op);
    if (op->m_attr.deadline != 0 && finish > op->m_attr.deadline) {
        if (op->m_attr.priority > worstMissed) {
            worstMissed = op->m_attr.priority;
            missCount = 1;
        } else if (op->m_attr.priority == worstMissed) {
            ++missCount;
        }
    }
    return finish;
}

// @func 0x005FD1D0 fios::scheduler::insertOp
// Every insertion point is tried: the queue is simulated from now with the
// op at that point and scored by the highest priority that misses its
// deadline, then by how many miss at that priority. The best point wins;
// among equal points the one the priority / deadline order gives is kept,
// else the latest (first come, first served). An op without a deadline gets
// one far in the future first.
void Scheduler::InsertOp(Op* op)
{
    if (op->m_attr.deadline == 0)
        op->m_attr.deadline = plat::GetSystemTimeUsec() + kNoDeadlineUsec;
    std::vector<Op*>& queue = m_state->queue;
    const uint64_t now = plat::GetSystemTimeUsec();
    size_t natural = queue.size();
    for (size_t i = 0; i < queue.size(); ++i) {
        if (ServeBefore(op, queue[i])) {
            natural = i;
            break;
        }
    }
    size_t best = queue.size();
    int8_t bestWorst = 127;
    uint32_t bestCount = UINT32_MAX;
    bool bestIsNatural = false;
    for (size_t position = 0; position <= queue.size(); ++position) {
        int8_t worst = -128;
        uint32_t count = 0;
        uint64_t clock = now;
        for (size_t i = 0; i <= queue.size(); ++i) {
            const Op* current = i == position ? op : queue[i < position ? i : i - 1];
            clock = SimulateOp(current, clock, worst, count);
        }
        const bool better = worst < bestWorst || (worst == bestWorst && count < bestCount);
        const bool tie = worst == bestWorst && count == bestCount;
        if (better || (tie && !bestIsNatural)) {
            best = position;
            bestWorst = worst;
            bestCount = count;
            bestIsNatural = position == natural;
        }
    }
    queue.insert(queue.begin() + std::ptrdiff_t(best), op);
}

// @func 0x00601190 fios::scheduler::cancelOpList
// Each op is marked cancelled and completed (its callback runs); waiters
// see it done.
void Scheduler::CancelOpList(std::vector<Op*>& ops)
{
    {
        std::lock_guard<std::mutex> guard(m_state->lock);
        for (Op* op : ops) {
            op->m_cancelled = true;
            op->m_error = kError_Cancelled;
        }
    }
    for (Op* op : ops) {
        RetireOp(op, op->m_path);
        Complete(op);
    }
    ops.clear();
}

void Scheduler::CancelQueuedOps()
{
    std::vector<Op*> cancelled;
    {
        std::lock_guard<std::mutex> guard(m_state->lock);
        cancelled.swap(m_state->queue);
    }
    CancelOpList(cancelled);
}

// @func 0x006012CC fios::scheduler::reschedule
// The queue is simulated from now. Ops whose cancel was requested leave it.
// The op where the worst deadline miss first shows up (highest priority
// missed, then the biggest overrun) is taken out and inserted again, so a
// queue that drifted behind the clock is repaired one op per pass.
void Scheduler::RescheduleQueue(std::vector<Op*>& cancelled)
{
    std::vector<Op*>& queue = m_state->queue;
    for (auto it = queue.begin(); it != queue.end();) {
        if ((*it)->m_cancelRequested) {
            cancelled.push_back(*it);
            it = queue.erase(it);
        } else {
            ++it;
        }
    }
    int8_t worst = -128;
    uint32_t count = 0;
    uint64_t clock = plat::GetSystemTimeUsec();
    size_t culprit = queue.size();
    uint64_t culpritOverrun = 0;
    for (size_t i = 0; i < queue.size(); ++i) {
        const int8_t worstBefore = worst;
        const uint32_t countBefore = count;
        clock = SimulateOp(queue[i], clock, worst, count);
        if (worst == worstBefore && count == countBefore)
            continue;   // this op made its deadline
        const uint64_t overrun = clock - queue[i]->m_attr.deadline;
        if (worst != worstBefore || culprit == queue.size() || overrun > culpritOverrun) {
            culprit = i;
            culpritOverrun = overrun;
        }
    }
    if (culprit < queue.size() && culprit != 0) {
        Op* op = queue[culprit];
        queue.erase(queue.begin() + std::ptrdiff_t(culprit));
        InsertOp(op);
    }
}

// @func 0x005FD67C fios::scheduler::isOpCached
// Only reads by path (or of an open handle's file) are looked up; the
// console asks each cache layer of the media stack, the PC has the one disk
// cache.
bool Scheduler::IsOpCached(const Op* op) const
{
    if (op->m_kind != OpKind::Read || op->m_path.empty() || (op->m_attr.opFlags & kOpFlag_NoCache))
        return false;
    std::unique_lock<std::mutex> cacheGuard(m_state->cacheLock, std::try_to_lock);
    if (!cacheGuard.owns_lock() || !m_state->diskCache)
        return false;
    return m_state->diskCache->IsRangeCached(op->m_path.c_str(), op->m_offset, op->m_requested);
}

// @func 0x00600408 fios::scheduler::startOp
// The op takes the slot; ops on a handle count as in flight on it so its
// close waits for them.
void Scheduler::StartOp(Op* op, IoSlot& slot)
{
    if (op->m_handle && op->m_kind != OpKind::Close)
        ++op->m_handle->m_inFlight;
    slot.op = op;
    slot.start.notify_one();
}

// @func 0x00600780 fios::scheduler::dispatchOps
// Each idle slot takes the first queued op it may serve: not one whose
// cancel is pending, and not a close while ops on its handle are still in
// flight. The cache slot only takes reads the disk cache can serve, looking
// a few ops down the queue for one; the stream slot only reads of sound
// streams.
bool Scheduler::DispatchOps()
{
    std::vector<Op*>& queue = m_state->queue;
    bool started = false;
    for (IoSlot& slot : m_state->slots) {
        if (slot.op || queue.empty())
            continue;
        size_t pick = queue.size();
        if (slot.index == kCacheSlot) {
            const size_t limit = std::min<size_t>(queue.size(), kCacheLookahead);
            for (size_t i = 0; i < limit; ++i) {
                if (!queue[i]->m_cancelRequested && IsOpCached(queue[i])) {
                    pick = i;
                    break;
                }
            }
        } else {
            for (size_t i = 0; i < queue.size(); ++i) {
                const Op* op = queue[i];
                if (op->m_cancelRequested)
                    continue;
                if (op->m_kind == OpKind::Close && op->m_handle && op->m_handle->m_inFlight != 0)
                    continue;
                if (slot.index == kStreamSlot &&
                    (!IsReadOp(op->m_kind) || !(op->m_attr.opFlags & kOpFlag_SoundStream)))
                    continue;
                pick = i;
                break;
            }
        }
        if (pick == queue.size())
            continue;
        Op* op = queue[pick];
        queue.erase(queue.begin() + std::ptrdiff_t(pick));
        StartOp(op, slot);
        started = true;
    }
    return started;
}

// @func 0x005FC864 fios::scheduler::getAllocator
Allocator* Scheduler::GetAllocator() const
{
    return m_state->allocator ? m_state->allocator : &DefaultAllocator();
}

void Scheduler::SetAllocator(Allocator* allocator)
{
    m_state->allocator = allocator;
}

// @func 0x00600B20 fios::scheduler::retireOp
void Scheduler::RetireOp(Op* op, const std::string& path)
{
    if (op->m_kind == OpKind::Close && op->m_cancelled && op->m_handle) {
        ReleaseHandle(op->m_handle);
        op->m_handle = nullptr;
    }
    if (trace::IsEnabled())
        trace::OpCompleted(int32_t(op->m_id), op->m_error, path.c_str());
}

// @func 0x005FC90C fios::Scheduler::GetDefault
Scheduler* Scheduler::GetDefault()
{
    static Scheduler s_scheduler(nullptr);
    Scheduler*& slot = GetStatics().schedulers[0];
    if (!slot)
        slot = &s_scheduler;
    return slot;
}

// @func 0x005FCB1C fios::Scheduler::SetDefault
void Scheduler::SetDefault(Scheduler* scheduler)
{
    // Only a live scheduler is accepted (null clears the slot).
    if (scheduler && !IsValid(scheduler))
        return;
    GetStatics().schedulers[0] = scheduler;
}

// @func 0x005FD9DC fios::scheduler::scheduler
// Stacks the dearchiver and the overlay layer on the media (the platform media when there is
// none), claims the media for this scheduler and starts the I/O thread.
Scheduler::Scheduler(Media* media) : m_state(std::make_unique<State>())
{
    if (!media) {
        m_state->ownedMedia = std::make_unique<HostMedia>("");
        media = m_state->ownedMedia.get();
    }
    m_state->media = media;
    m_state->dearchiver = std::make_unique<DearchiverLayer>(media);
    m_state->overlay = std::make_unique<OverlayLayer>(m_state->dearchiver.get());
    m_state->overlay->SetScheduler(this);
    // What the media is and the first guesses of its speed.
    MediaInfo info;
    InitMedia(m_state->dearchiver.get(), &info);
    ServiceTimes times;
    if (QueryServiceTimes(m_state->dearchiver.get(), &times) == kError_None && times.perOp > 0.0) {
        m_state->weights[kVar_Op] = times.perOp;
        m_state->weights[kVar_Path] = times.perPath;
        m_state->weights[kVar_KiB] = times.perKiB;
    }
    for (int i = 0; i < kIoSlotCount; ++i) {
        m_state->slots[i].index = i;
        m_state->slots[i].thread = std::thread(&Scheduler::IoSlotEntry, &m_state->slots[i], this);
    }
    m_state->worker = std::thread(&Scheduler::DispatcherEntry, this);
}

// @func 0x00601E58 fios::scheduler::~scheduler
// @func 0x00603AF0 fios::scheduler::~scheduler (complete-object variant; 0x00601E58 also frees)
// Stops accepting ops, cancels what is still queued, stops the I/O thread,
// takes the media stack down and prints the statistics.
Scheduler::~Scheduler()
{
    {
        std::lock_guard<std::mutex> guard(m_state->lock);
        m_state->accepting = false;
    }
    CancelQueuedOps();
    {
        std::lock_guard<std::mutex> guard(m_state->lock);
        m_state->quit = true;
    }
    m_state->wake.notify_all();
    m_state->finished.notify_all();
    if (m_state->worker.joinable())
        m_state->worker.join();
    for (IoSlot& slot : m_state->slots) {
        slot.start.notify_all();
        if (slot.thread.joinable())
            slot.thread.join();
    }
    m_state->overlay.reset();
    m_state->dearchiver.reset();
    if (m_state->media && m_state->media->GetScheduler() == this)
        m_state->media->SetScheduler(nullptr);
    for (FileHandle* handle : m_state->openHandles)
        delete handle;
    for (FileHandle* handle : m_state->freeHandles)
        delete handle;
    for (Op* op : m_state->freeOps)
        delete op;
    if (m_state->completedOps != 0) {
        platform::Log("Scheduler shutting down\n");
        platform::Log("  Total ops completed: %d\n", int(m_state->completedOps));
        platform::Log("  Ops completed by overlap: %d\n", int(m_state->completedByOverlap));
        platform::Log("  Emax = %lld ms\n", (long long)(m_state->maxErrorUsec / 1000));
        platform::Log("  Variables:\n");
        for (int i = 0; i < kVar_Count; ++i)
            platform::Log("  %s = %lld us\n", kVariableNames[i], (long long)m_state->weights[i]);
    }
}

// @func 0x005FE29C fios::scheduler::createSchedulerForMedia
// The media's own scheduler when it already has one; otherwise a new one is
// made for it. FIOS must be initialised first.
Scheduler* Scheduler::CreateForMedia(Media* media)
{
    if (!IsInitialized()) {
        platform::Log("Must call FIOSInit before fios::scheduler::createSchedulerForMedia!\n");
        return nullptr;
    }
    if (!media)
        return nullptr;
    if (Scheduler* existing = media->GetScheduler())
        return existing;
    auto* scheduler = new Scheduler(media);
    media->SetScheduler(scheduler);
    return scheduler;
}

// @func 0x007B0D88 fios::scheduler::isValid
bool Scheduler::IsValid(const Scheduler* scheduler)
{
    return scheduler && scheduler->m_stamp.IsValid();
}

// @func 0x007B0D60 fios::filehandle::isValid
bool FileHandle::IsValid(const FileHandle* handle)
{
    return handle && handle->m_stamp.IsValid();
}

// The handle must still carry its stamp when it goes (its platform object then retires it).
// @func 0x0060D724 fios::filehandle::~filehandle
FileHandle::~FileHandle()
{
    assert(IsValid(this));
}

// @func 0x007B05C4 fios::op::isValid
bool Op::IsValid(const Op* op)
{
    return op && op->m_stamp.IsValid();
}

void Scheduler::Destroy(Scheduler* scheduler)
{
    if (scheduler && scheduler != GetDefault())
        delete scheduler;
}

Media* Scheduler::GetMedia() const
{
    return m_state->overlay.get();
}

// ---------------------------------------------------------------------------
// Operations
// ---------------------------------------------------------------------------

// @func 0x005FCC20 fios::scheduler::allocateOp
// Null once the scheduler is shutting down. Unknown op flags are reported
// and dropped. Every op gets the next serial number; live / peak counts are
// kept for the statistics.
Op* Scheduler::AllocateOp(const OpAttributes* attr)
{
    std::lock_guard<std::mutex> guard(m_state->lock);
    if (!m_state->accepting)
        return nullptr;
    Op* op;
    if (!m_state->freeOps.empty()) {
        op = m_state->freeOps.back();
        m_state->freeOps.pop_back();
        op->Reset();
    } else {
        op = new Op(this);
    }
    op->m_scheduler = this;
    if (attr) {
        op->m_attr = *attr;
        if (attr->opFlags & ~uint32_t(kOpFlag_ValidMask)) {
            platform::Log("Invalid fios::opattr_t.opflags: 0x%08X     Valid mask: 0x%08X\n", attr->opFlags,
                          uint32_t(kOpFlag_ValidMask));
            op->m_attr.opFlags &= kOpFlag_ValidMask;
        }
    }
    op->m_id = s_nextOpId.fetch_add(1);
    ++m_state->activeOps;
    m_state->peakOps = std::max(m_state->peakOps, m_state->activeOps);
    return op;
}

void Scheduler::ReleaseOp(Op* op)
{
    std::lock_guard<std::mutex> guard(m_state->lock);
    --m_state->activeOps;
    m_state->freeOps.push_back(op);
}

// @func 0x005F8B80 fios::op::complete
// The op's callback runs first (it may delete the op), then the op is
// marked done and its waiters are woken.
// NOTE: the console marks the op done before the callback and guards the
// op with its own lock; the PC order keeps a DeleteOp from another thread
// from freeing the op under its callback.
void Scheduler::Complete(Op* op)
{
    if (op->m_attr.callback) {
        {
            std::lock_guard<std::mutex> guard(m_state->lock);
            op->m_inCallback = true;
            op->m_callbackThread = std::this_thread::get_id();
        }
        op->m_attr.callback(op->m_attr.callbackContext, op, kOpEvent_Completed);
    }
    bool release = false;
    {
        std::lock_guard<std::mutex> guard(m_state->lock);
        op->m_inCallback = false;
        op->m_done = true;
        release = op->m_deleteRequested;
    }
    m_state->finished.notify_all();
    if (release)
        ReleaseOp(op);
}

// @func 0x005FE8FC fios::scheduler::completeOpWithoutExecuting
// An op rejected before it was queued (bad parameters, bad path) completes
// at once with the error already stored in it.
Op* Scheduler::CompleteUnexecuted(Op* op)
{
    if (trace::IsEnabled())
        trace::OpCompleted(int32_t(op->m_id), op->m_error, op->m_path.c_str());
    Complete(op);
    return op;
}

// @func 0x005FE9B8 fios::scheduler::submitOp
// Checks the op flags and, for path operations, the path; a bad op
// completes at once. Otherwise the op is queued and the I/O thread woken.
Op* Scheduler::Submit(Op* op)
{
    if (op->m_attr.opFlags & ~uint32_t(kOpFlag_ValidMask)) {
        op->m_attr.opFlags &= kOpFlag_ValidMask;
        op->m_error = kError_BadParam;
        return CompleteUnexecuted(op);
    }
    if (IsPathOp(op->m_kind) && (op->m_path.empty() || op->m_path.size() >= kMaxPathLength)) {
        platform::Log("Op path too long or invalid: '%s'\n", op->m_path.c_str());
        op->m_error = kError_BadPath;
        return CompleteUnexecuted(op);
    }
    if (trace::IsEnabled())
        trace::OpPhase(trace::PhaseAccept(), int32_t(op->m_id), uint32_t(op->m_kind), op->m_offset,
                       int64_t(op->m_requested), op->m_path.c_str());
    {
        std::lock_guard<std::mutex> guard(m_state->lock);
        op->m_sequence = m_state->nextSequence++;
        InsertOp(op);
    }
    m_state->wake.notify_one();
    return op;
}

// @func 0x005FE4BC fios::scheduler::allocateFileHandle
// A recycled handle when there is one; the handle joins the open list and
// the peak handle count is kept.
FileHandle* Scheduler::AllocateHandle(const std::string& path, uint32_t openFlags)
{
    if (path.empty() || path.size() >= kMaxPathLength) {
        platform::Log("Filehandle path too long or invalid: '%s'\n", path.c_str());
        return nullptr;
    }
    std::lock_guard<std::mutex> guard(m_state->lock);
    FileHandle* handle;
    if (!m_state->freeHandles.empty()) {
        handle = m_state->freeHandles.back();
        m_state->freeHandles.pop_back();
    } else {
        handle = new FileHandle(this);
    }
    handle->m_offset = 0;
    handle->m_path = path;
    handle->m_openFlags = openFlags;
    handle->m_owner = this;
    handle->m_prefetch = false;
    m_state->openHandles.push_back(handle);
    m_state->peakHandles = std::max(m_state->peakHandles, uint32_t(m_state->openHandles.size()));
    return handle;
}

// @func 0x0060002C fios::scheduler::releaseFileHandle
// Closes the file and puts the handle back on the free list.
void Scheduler::ReleaseHandle(FileHandle* handle)
{
    if (!handle)
        return;
    handle->m_file.reset();
    handle->m_path.clear();
    std::lock_guard<std::mutex> guard(m_state->lock);
    auto it = std::find(m_state->openHandles.begin(), m_state->openHandles.end(), handle);
    if (it != m_state->openHandles.end())
        m_state->openHandles.erase(it);
    m_state->freeHandles.push_back(handle);
}

// @func 0x005FEF14 fios::Scheduler::OpenFile
Op* Scheduler::OpenFile(const OpAttributes* attr, const char* path, uint32_t openFlags, FileHandle** outHandle)
{
    if (outHandle)
        *outHandle = nullptr;
    Op* op = AllocateOp(attr);
    if (!op)
        return nullptr;
    op->m_kind = OpKind::Open;
    op->m_path = path ? path : "";
    op->m_openFlags = openFlags;
    op->m_outHandle = outHandle;
    return Submit(op);
}

// @func 0x00603514 fios::Scheduler::ReadFile
Op* Scheduler::ReadFile(const OpAttributes* attr, FileHandle* handle, void* dst, uint64_t offset, uint64_t size)
{
    Op* op = AllocateOp(attr);
    if (!op)
        return nullptr;
    op->m_kind = OpKind::Read;
    op->m_handle = handle;
    op->m_dst = dst;
    op->m_offset = offset;
    op->m_requested = size;
    if (handle)
        op->m_path = handle->m_path;
    return Submit(op);
}

// @func 0x006001D4 fios::Scheduler::CloseFile
Op* Scheduler::CloseFile(const OpAttributes* attr, FileHandle* handle)
{
    Op* op = AllocateOp(attr);
    if (!op)
        return nullptr;
    op->m_kind = OpKind::Close;
    op->m_handle = handle;
    if (handle)
        op->m_path = handle->m_path;
    return Submit(op);
}

// @func 0x005FFBF8 fios::scheduler::readFile (by path)
// Opens, reads and closes `path` in one op. A negative offset or size is
// rejected.
Op* Scheduler::ReadFile(const OpAttributes* attr, const char* path, void* dst, uint64_t offset, uint64_t size)
{
    Op* op = AllocateOp(attr);
    if (!op)
        return nullptr;
    op->m_kind = OpKind::Read;
    op->m_path = path ? path : "";
    op->m_dst = dst;
    op->m_offset = offset;
    op->m_requested = size;
    if (int64_t(offset) < 0 || int64_t(size) < 0 || (!dst && size)) {
        op->m_error = kError_BadParam;
        return CompleteUnexecuted(op);
    }
    if (op->m_path.empty()) {
        op->m_error = kError_BadPath;
        return CompleteUnexecuted(op);
    }
    return Submit(op);
}

// @func 0x005FFA08 fios::scheduler::writeFile (by path)
Op* Scheduler::WriteFile(const OpAttributes* attr, const char* path, const void* src, uint64_t offset, uint64_t size)
{
    Op* op = AllocateOp(attr);
    if (!op)
        return nullptr;
    op->m_kind = OpKind::Write;
    op->m_path = path ? path : "";
    op->m_src = src;
    op->m_offset = offset;
    op->m_requested = size;
    if (int64_t(offset) < 0 || int64_t(size) < 0 || (!src && size)) {
        op->m_error = kError_BadParam;
        return CompleteUnexecuted(op);
    }
    if (op->m_path.empty()) {
        op->m_error = kError_BadPath;
        return CompleteUnexecuted(op);
    }
    return Submit(op);
}

// @func 0x0060381C fios::scheduler::writeFile
// The handle must be one of this scheduler's, opened for writing; a negative size is
// rejected. Failures complete the op at once with the error.
Op* Scheduler::WriteFile(const OpAttributes* attr, FileHandle* handle, const void* src, int64_t offset, int64_t size)
{
    Op* op = AllocateOp(attr);
    if (!op)
        return nullptr;
    op->m_kind = OpKind::Write;
    op->m_handle = handle;
    op->m_src = src;
    op->m_requested = uint64_t(size);
    if (!FileHandle::IsValid(handle) || handle->m_owner != this) {
        op->m_handle = nullptr;
        op->m_error = kError_BadHandle;
        return CompleteUnexecuted(op);
    }
    if (!(handle->m_openFlags & kOpen_Write)) {
        op->m_error = kError_ReadOnly;
        return CompleteUnexecuted(op);
    }
    if (size < 0) {
        op->m_error = kError_BadParam;
        return CompleteUnexecuted(op);
    }
    {
        std::lock_guard<std::mutex> guard(handle->m_positionLock);
        if (offset == -1) {
            offset = handle->m_offset;
            handle->m_offset += size;
        }
    }
    op->m_offset = uint64_t(offset);
    op->m_path = handle->m_path;
    return Submit(op);
}

// @func 0x005FFE10 fios::scheduler::statFile
Op* Scheduler::StatFile(const OpAttributes* attr, const char* path, StatInfo* outStat)
{
    Op* op = AllocateOp(attr);
    if (!op)
        return nullptr;
    op->m_kind = OpKind::Stat;
    op->m_path = path ? path : "";
    op->m_outStat = outStat;
    if (!outStat) {
        op->m_error = kError_BadParam;
        return CompleteUnexecuted(op);
    }
    return Submit(op);
}

// @func 0x005FF19C fios::scheduler::readDirectory
// Entry `index` of the directory; a negative index is a bad offset.
Op* Scheduler::ReadDirectory(const OpAttributes* attr, const char* path, uint64_t index, DirEntry* outEntry)
{
    Op* op = AllocateOp(attr);
    if (!op)
        return nullptr;
    op->m_kind = OpKind::ReadDir;
    op->m_path = path ? path : "";
    op->m_offset = index;
    op->m_outEntry = outEntry;
    if (op->m_path.empty()) {
        op->m_error = kError_BadPath;
        return CompleteUnexecuted(op);
    }
    if (int64_t(index) < 0) {
        op->m_error = kError_BadOffset;
        return CompleteUnexecuted(op);
    }
    if (!outEntry) {
        op->m_error = kError_BadParam;
        return CompleteUnexecuted(op);
    }
    return Submit(op);
}

// @func 0x005FF8A4 fios::scheduler::createDirectory
Op* Scheduler::MakeDirectory(const OpAttributes* attr, const char* path)
{
    Op* op = AllocateOp(attr);
    if (!op)
        return nullptr;
    op->m_kind = OpKind::CreateDir;
    op->m_path = path ? path : "";
    return Submit(op);
}

// @func 0x005FF740 fios::scheduler::unlinkFile
Op* Scheduler::UnlinkFile(const OpAttributes* attr, const char* path)
{
    Op* op = AllocateOp(attr);
    if (!op)
        return nullptr;
    op->m_kind = OpKind::Unlink;
    op->m_path = path ? path : "";
    return Submit(op);
}

// @func 0x005FF34C fios::scheduler::resolve
Op* Scheduler::ResolvePath(const OpAttributes* attr, const char* path, std::string* outResolved)
{
    Op* op = AllocateOp(attr);
    if (!op)
        return nullptr;
    op->m_kind = OpKind::Resolve;
    op->m_path = path ? path : "";
    op->m_outPath = outResolved;
    if (!outResolved) {
        op->m_error = kError_BadParam;
        return CompleteUnexecuted(op);
    }
    return Submit(op);
}

// @func 0x005FED28 fios::scheduler::syncFile
// The handle must be one of this scheduler's.
Op* Scheduler::SyncFile(const OpAttributes* attr, FileHandle* handle)
{
    Op* op = AllocateOp(attr);
    if (!op)
        return nullptr;
    op->m_kind = OpKind::Sync;
    op->m_handle = handle;
    if (!handle || handle->m_owner != this) {
        op->m_error = kError_BadHandle;
        return CompleteUnexecuted(op);
    }
    op->m_path = handle->m_path;
    return Submit(op);
}

// @func 0x005FF4F4 fios::scheduler::prefetchFile
// A lowest-priority read of the range into the scheduler's block cache.
// NOTE: the console queues this as an open of a prefetch file handle that
// its cache layer fills; the PC reads the range through the block cache
// (nothing to warm without one).
Op* Scheduler::PrefetchFile(const OpAttributes* attr, const char* path, uint64_t offset, uint64_t size)
{
    Op* op = AllocateOp(attr);
    if (!op)
        return nullptr;
    op->m_kind = OpKind::Prefetch;
    op->m_path = path ? path : "";
    op->m_offset = offset;
    op->m_requested = size;
    op->m_attr.priority = kPrefetchPriority;
    if (op->m_path.empty()) {
        op->m_error = kError_BadPath;
        return CompleteUnexecuted(op);
    }
    if (int64_t(offset) < 0 || int64_t(size) < 0) {
        op->m_error = kError_BadParam;
        return CompleteUnexecuted(op);
    }
    return Submit(op);
}

Op* Scheduler::RunTask(const OpAttributes* attr, std::function<uint32_t()> task)
{
    Op* op = AllocateOp(attr);
    if (!op)
        return nullptr;
    op->m_kind = OpKind::Task;
    op->m_task = std::move(task);
    return Submit(op);
}

bool Scheduler::IsIoThread() const
{
    const std::thread::id self = std::this_thread::get_id();
    if (self == m_state->worker.get_id())
        return true;
    for (const IoSlot& slot : m_state->slots)
        if (self == slot.thread.get_id())
            return true;
    return false;
}

// @func 0x005FC888 fios::scheduler::isIdle
bool Scheduler::IsIdle() const
{
    std::lock_guard<std::mutex> guard(m_state->lock);
    return m_state->activeOps == 0;
}

uint32_t Scheduler::ActiveOpCount() const
{
    std::lock_guard<std::mutex> guard(m_state->lock);
    return m_state->activeOps;
}

uint32_t Scheduler::PeakOpCount() const
{
    std::lock_guard<std::mutex> guard(m_state->lock);
    return m_state->peakOps;
}

uint32_t Scheduler::PeakHandleCount() const
{
    std::lock_guard<std::mutex> guard(m_state->lock);
    return m_state->peakHandles;
}

void Scheduler::WaitOp(Op* op)
{
    if (!op)
        return;
    std::unique_lock<std::mutex> guard(m_state->lock);
    m_state->finished.wait(guard, [op] { return op->m_done; });
}

// @func 0x005F8A38 fios::op::syncWaitAndDelete
uint32_t Scheduler::WaitAndDelete(Op* op, uint64_t* outFulfilled)
{
    if (!op)
        return kError_NoMem;
    const uint32_t error = WaitOps(&op, 1);
    if (outFulfilled)
        *outFulfilled = op->FulfilledSize();
    DeleteOp(op);
    return error;
}

// @func 0x005F8370 fios::op::scanOps
void Scheduler::ScanOps(Op* const* ops, uint32_t count, uint32_t& done, uint32_t& firstError)
{
    done = 0;
    firstError = kError_None;
    for (uint32_t i = 0; i < count; ++i) {
        const Op* op = ops[i];
        if (!op || !op->m_done)
            continue;
        ++done;
        if (firstError == kError_None && op->m_error != kError_None)
            firstError = op->m_error;
    }
}

// @func 0x005F886C fios::op::wait
uint32_t Scheduler::WaitOps(Op* const* ops, uint32_t count, uint64_t timeoutUsec)
{
    if (!ops || !count)
        return kError_NoMem;
    uint32_t done = 0;
    uint32_t firstError = kError_None;
    std::unique_lock<std::mutex> guard(m_state->lock);
    auto allDone = [&] {
        ScanOps(ops, count, done, firstError);
        return done >= count;
    };
    if (timeoutUsec == 0)
        m_state->finished.wait(guard, allDone);
    else
        m_state->finished.wait_for(guard, std::chrono::microseconds(timeoutUsec), allDone);
    return done >= count ? firstError : kError_Timeout;
}

// @func 0x005FCA64 fios::scheduler::cancelOpInternal
// @func 0x005FCAEC fios::scheduler::cancelOp
// A queued op is taken off the queue and completes as cancelled; one being
// served only gets the request (it finishes normally). Closes are left alone
// unless asked for, so a handle is never leaked.
void Scheduler::CancelOp(Op* op, bool includeClose)
{
    if (!op || (op->m_kind == OpKind::Close && !includeClose))
        return;
    bool dequeued = false;
    {
        std::lock_guard<std::mutex> guard(m_state->lock);
        op->m_cancelRequested = true;
        auto it = std::find(m_state->queue.begin(), m_state->queue.end(), op);
        if (it != m_state->queue.end()) {
            m_state->queue.erase(it);
            dequeued = true;
        }
    }
    if (dequeued) {
        op->m_cancelled = true;
        op->m_error = kError_Cancelled;
        CompleteUnexecuted(op);
    }
}

// @func 0x005FE784 fios::Scheduler::DeleteOp
// A queued operation is cancelled; one being served is waited for.
void Scheduler::DeleteOp(Op* op)
{
    if (!op)
        return;
    bool closeHandle = false;
    {
        std::unique_lock<std::mutex> guard(m_state->lock);
        if (op->m_inCallback && op->m_callbackThread == std::this_thread::get_id()) {
            // From the operation's own completion callback: freed once the
            // callback returns.
            op->m_deleteRequested = true;
            return;
        }
        auto it = std::find(m_state->queue.begin(), m_state->queue.end(), op);
        if (it != m_state->queue.end()) {
            m_state->queue.erase(it);
            op->m_cancelled = true;
            op->m_done = true;
            op->m_error = kError_Cancelled;
        }
        m_state->finished.wait(guard, [op] { return op->m_done; });
        closeHandle = op->m_kind == OpKind::Close && op->m_cancelled;
    }
    // A cancelled close still releases its file.
    if (closeHandle)
        ReleaseHandle(op->m_handle);
    if (op->m_attr.callback)
        op->m_attr.callback(op->m_attr.callbackContext, op, kOpEvent_Deleted);
    ReleaseOp(op);
}

// Highest priority first, then the earliest deadline (none = last), then
// submission order.
bool Scheduler::ServeBefore(const Op* a, const Op* b)
{
    if (a->m_attr.priority != b->m_attr.priority)
        return a->m_attr.priority > b->m_attr.priority;
    const uint64_t da = a->m_attr.deadline ? a->m_attr.deadline : UINT64_MAX;
    const uint64_t db = b->m_attr.deadline ? b->m_attr.deadline : UINT64_MAX;
    if (da != db)
        return da < db;
    return a->m_sequence < b->m_sequence;
}

// @func 0x005F8D44 fios::scheduler::shareReadData
// When `source` (a finished read) covers the start or the end of what the
// queued read `target` still needs from the same file, those bytes are
// copied over so `target` only reads the rest. Returns true when something
// was copied.
bool Scheduler::ShareReadData(const Op* source, Op* target)
{
    if (source == target || !IsReadOp(source->m_kind) || !IsReadOp(target->m_kind))
        return false;
    if (source->m_error != kError_None || source->m_fulfilled == 0 || !target->m_dst)
        return false;
    // Same file: the same handle, or the same path on the same scheduler.
    const bool sameFile = (source->m_handle && source->m_handle == target->m_handle) ||
                          (!source->m_path.empty() && source->m_path == target->m_path &&
                           source->m_scheduler == target->m_scheduler);
    if (!sameFile)
        return false;

    const uint64_t srcBegin = source->m_offset;
    const uint64_t srcEnd = source->m_offset + source->m_fulfilled;
    const uint64_t needBegin = target->m_offset + target->m_sharedFront;
    const uint64_t needEnd = target->m_offset + target->m_requested - target->m_sharedBack;
    if (needBegin >= needEnd)
        return false;
    const auto* src = static_cast<const uint8_t*>(source->m_dst);
    auto* dst = static_cast<uint8_t*>(target->m_dst);

    if (needBegin >= srcBegin && needBegin < srcEnd) {
        const uint64_t length = std::min(srcEnd, needEnd) - needBegin;
        std::memcpy(dst + (needBegin - target->m_offset), src + (needBegin - srcBegin), size_t(length));
        target->m_sharedFront += length;
        return true;
    }
    if (needEnd > srcBegin && needEnd <= srcEnd) {
        const uint64_t begin = std::max(srcBegin, needBegin);
        const uint64_t length = needEnd - begin;
        std::memcpy(dst + (begin - target->m_offset), src + (begin - srcBegin), size_t(length));
        target->m_sharedBack += length;
        return true;
    }
    return false;
}

// @func 0x005FC8AC fios::scheduler::ioThreadHasWork
// Lock held: shutting down, or a queued op and an idle slot.
bool Scheduler::HasWork() const
{
    if (m_state->quit)
        return true;
    if (m_state->queue.empty())
        return false;
    for (const IoSlot& slot : m_state->slots)
        if (!slot.op)
            return true;
    return false;
}

// @func 0x006024EC fios::scheduler::threadMain
// The dispatcher: whenever ops are queued and a slot is idle, the queue is
// repaired against the clock and ops are handed to the slots.
void Scheduler::Run()
{
    for (;;) {
        std::vector<Op*> cancelled;
        {
            std::unique_lock<std::mutex> guard(m_state->lock);
            m_state->wake.wait(guard, [this] { return HasWork(); });
            if (m_state->quit)
                break;
            RescheduleQueue(cancelled);
            // Nothing could start (e.g. only the cached-read slot idle, or a
            // close waiting for its handle): sleep until a slot is free again
            // or an op arrives. The lock is kept from the look at the slots to
            // the wait, so that neither can slip through in between.
            if (!DispatchOps() && cancelled.empty())
                m_state->wake.wait_for(guard, std::chrono::milliseconds(5));
        }
        CancelOpList(cancelled);
    }
    for (IoSlot& slot : m_state->slots)
        slot.start.notify_all();
}

// Entry of the dispatcher thread (its argument is the scheduler).
// @func 0x0060350C fios::scheduler::threadEntry
void Scheduler::DispatcherEntry(Scheduler* scheduler)
{
    scheduler->Run();
}

// @func 0x00601E48 fios::scheduler::ioThreadEntry
void Scheduler::IoSlotEntry(IoSlot* slot, Scheduler* scheduler)
{
    scheduler->IoSlotMain(*slot);
}

// @func 0x00601848 fios::scheduler::ioThreadMain
void Scheduler::IoSlotMain(IoSlot& slot)
{
    for (;;) {
        Op* op = nullptr;
        {
            std::unique_lock<std::mutex> guard(m_state->lock);
            slot.start.wait(guard, [&] { return slot.op || m_state->quit; });
            if (!slot.op)
                return;
            op = slot.op;
        }
        ServeOp(op);
        {
            std::lock_guard<std::mutex> guard(m_state->lock);
            slot.op = nullptr;
        }
        m_state->wake.notify_all();
    }
}

// Executes `op`, learns its service time, lets queued reads of the same
// range take their bytes from it and completes it.
void Scheduler::ServeOp(Op* op)
{
    const bool coveredByOverlap = IsReadOp(op->m_kind) && op->m_requested != 0 &&
                                  op->m_sharedFront + op->m_sharedBack >= op->m_requested;
    FileHandle* handle = op->m_handle;
    const uint64_t started = plat::GetSystemTimeUsec();
    Execute(op);
    if (op->m_kind != OpKind::Task && !op->m_cancelled)
        LearnServiceTime(op, plat::GetSystemTimeUsec() - started);
    {
        std::lock_guard<std::mutex> guard(m_state->lock);
        ++m_state->completedOps;
        if (coveredByOverlap)
            ++m_state->completedByOverlap;
        if (handle && op->m_kind != OpKind::Close && handle->m_inFlight > 0)
            --handle->m_inFlight;
        if (IsReadOp(op->m_kind) && op->m_error == kError_None)
            for (Op* queued : m_state->queue)
                ShareReadData(op, queued);
    }
    Complete(op);
}

void Scheduler::Execute(Op* op)
{
    if (trace::IsEnabled()) {
        // Tasks are traced as RESOLVE.
        const uint32_t kind = op->m_kind == OpKind::Task ? uint32_t(OpKind::Resolve) : uint32_t(op->m_kind);
        trace::OpPhase(trace::PhaseExecute(), int32_t(op->m_id), kind, op->m_offset, int64_t(op->m_requested),
                       op->m_path.c_str());
    }
    struct Retire {
        Scheduler* scheduler; Op* op; std::string path;
        ~Retire() { scheduler->RetireOp(op, path); }
    };
    // The handle (and its path) is gone after a close completes.
    Retire retire{ this, op, op->m_handle && op->m_path.empty() ? op->m_handle->Path() : op->m_path };
    if (op->m_cancelRequested) {
        op->m_cancelled = true;
        op->m_error = kError_Cancelled;
        return;
    }
    Media* media = GetMedia();

    // Reads one range of `file`, through the block cache when there is one.
    auto readRange = [this, op](plat::File* file, const std::string& path, uint64_t offset, void* dst,
                                uint64_t length) -> uint64_t {
        auto fill = [file](uint64_t at, void* out, size_t bytes) -> size_t {
            if (!file->Seek(int64_t(at), 0))
                return 0;
            return file->Read(out, bytes);
        };
        // The slots share the caches: one cache read at a time.
        std::lock_guard<std::mutex> cacheGuard(m_state->cacheLock);
        if (cache::DiskCache* diskCache = m_state->diskCache.get();
            diskCache && !(op->m_attr.opFlags & kOpFlag_NoCache)) {
            StatInfo stat;
            const bool statOk = GetMedia()->Stat(path, stat) == kError_None;
            return diskCache->Read(path.c_str(), statOk ? int64_t(stat.modifiedTime) : -1,
                                   statOk ? int64_t(stat.size) : -1, offset, dst, length,
                                   uint16_t(op->m_attr.opFlags), fill, int32_t(op->m_id));
        }
        cache::BlockCache* blockCache = m_state->cache.get();
        if (blockCache && !(op->m_attr.opFlags & kOpFlag_NoCache))
            return blockCache->Read(path.c_str(), 0, file->Size(), offset, dst, length, uint16_t(op->m_attr.opFlags),
                                    fill);
        return fill(offset, dst, size_t(length));
    };

    switch (op->m_kind) {
    case OpKind::Open: {
        std::unique_ptr<plat::File> file = media->Open(op->m_path, op->m_openFlags);
        if (!file) {
            op->m_error = kError_BadPath;
            return;
        }
        FileHandle* handle = AllocateHandle(op->m_path, op->m_openFlags);
        if (!handle) {
            op->m_error = kError_BadPath;
            return;
        }
        handle->m_file = std::move(file);
        if (op->m_outHandle)
            *op->m_outHandle = handle;
        op->m_error = kError_None;
        return;
    }
    case OpKind::Read: {
        std::unique_ptr<plat::File> pathFile;
        plat::File* file = nullptr;
        if (op->m_handle) {
            file = op->m_handle->m_file.get();
        } else if (!op->m_path.empty()) {
            pathFile = media->Open(op->m_path, kOpen_Read);
            file = pathFile.get();
            if (!file) {
                op->m_error = kError_BadPath;
                return;
            }
        }
        if (!file) {
            op->m_error = kError_BadHandle;
            return;
        }
        // Bytes another read already supplied are skipped.
        const uint64_t begin = op->m_sharedFront;
        const uint64_t end = op->m_requested - op->m_sharedBack;
        uint64_t got = 0;
        if (end > begin)
            got = readRange(file, op->m_handle ? op->m_handle->Path() : op->m_path, op->m_offset + begin, static_cast<uint8_t*>(op->m_dst) + begin,
                            end - begin);
        const uint64_t total = (got == end - begin) ? op->m_requested : begin + got;
        {
            std::lock_guard<std::mutex> guard(m_state->lock);
            op->m_fulfilled = total;
        }
        op->m_error = total == op->m_requested ? kError_None : kError_EOF;
        return;
    }
    case OpKind::Write: {
        std::unique_ptr<plat::File> pathFile;
        plat::File* file = nullptr;
        if (op->m_handle) {
            file = op->m_handle->m_file.get();
        } else {
            pathFile = media->Open(op->m_path, kOpen_Write);
            file = pathFile.get();
        }
        if (!file) {
            op->m_error = kError_BadPath;
            return;
        }
        const size_t written = file->Seek(int64_t(op->m_offset), 0) ? file->Write(op->m_src, size_t(op->m_requested))
                                                                     : 0;
        {
            std::lock_guard<std::mutex> cacheGuard(m_state->cacheLock);
            if (m_state->cache)
                m_state->cache->Flush(op->m_path.c_str());
            if (m_state->diskCache)
                m_state->diskCache->Flush(op->m_path.c_str());
        }
        {
            std::lock_guard<std::mutex> guard(m_state->lock);
            op->m_fulfilled = written;
        }
        op->m_error = written == op->m_requested ? kError_None : kError_Access;
        return;
    }
    case OpKind::Close:
        if (!op->m_handle) {
            op->m_error = kError_BadHandle;
            return;
        }
        ReleaseHandle(op->m_handle);
        op->m_handle = nullptr;
        op->m_error = kError_None;
        return;
    case OpKind::Sync:
        op->m_error = op->m_handle && op->m_handle->m_file ? kError_None : kError_BadHandle;
        return;
    case OpKind::Stat:
        op->m_error = media->Stat(op->m_path, *op->m_outStat);
        return;
    case OpKind::ReadDir:
        op->m_error = media->ReadDirEntry(op->m_path, uint32_t(op->m_offset), *op->m_outEntry);
        return;
    case OpKind::CreateDir:
        op->m_error = media->MakeDirectory(op->m_path);
        return;
    case OpKind::Unlink:
        {
            std::lock_guard<std::mutex> cacheGuard(m_state->cacheLock);
            if (m_state->cache)
                m_state->cache->Flush(op->m_path.c_str());
            if (m_state->diskCache)
                m_state->diskCache->Flush(op->m_path.c_str());
        }
        op->m_error = media->Unlink(op->m_path);
        return;
    case OpKind::Resolve:
        *op->m_outPath = m_state->overlay->ResolveName(op->m_path, int32_t(op->m_id));
        op->m_error = kError_None;
        return;
    case OpKind::Prefetch: {
        if (!m_state->cache && !m_state->diskCache) {
            // Without a cache of its own the scheduler leaves it to the media.
            MediaRequest request;
            request.command = MediaCommand::Prefetch;
            request.path = op->m_path;
            request.offset = op->m_offset;
            request.length = op->m_requested;
            op->m_error = media->Execute(request);
            return;
        }
        std::unique_ptr<plat::File> file = media->Open(op->m_path, kOpen_Read);
        if (!file) {
            op->m_error = kError_BadPath;
            return;
        }
        if (m_state->cache || m_state->diskCache) {
            const uint64_t fileSize = uint64_t(std::max<int64_t>(0, file->Size()));
            const uint64_t end = op->m_requested ? std::min(fileSize, op->m_offset + op->m_requested) : fileSize;
            std::vector<uint8_t> scratch(kPrefetchChunk);
            for (uint64_t at = op->m_offset; at < end && !op->m_cancelRequested;) {
                const uint64_t length = std::min<uint64_t>(kPrefetchChunk, end - at);
                const uint64_t got = readRange(file.get(), op->m_path, at, scratch.data(), length);
                if (got == 0)
                    break;
                at += got;
            }
        }
        op->m_error = kError_None;
        return;
    }
    case OpKind::Task:
        op->m_error = op->m_task ? op->m_task() : kError_BadParam;
        return;
    default:
        op->m_error = kError_BadParam;
        return;
    }
}

void Scheduler::SetCache(uint32_t blockSize, int blockCount)
{
    // Swapped on the I/O thread so no read is using the old cache.
    auto replacement = std::shared_ptr<cache::BlockCache>(
        blockCount > 0 && blockSize > 0 ? new cache::BlockCache(blockSize, blockCount) : nullptr);
    WaitAndDelete(RunTask(nullptr, [this, replacement]() -> uint32_t {
        std::lock_guard<std::mutex> cacheGuard(m_state->cacheLock);
        m_state->cache = replacement;
        return kError_None;
    }));
}

void Scheduler::SetDiskCache(const char* directory, uint32_t blockSize, int blockCount)
{
    std::shared_ptr<cache::DiskCache> replacement;
    if (directory && *directory && blockSize > 0 && blockCount > 0) {
        replacement = std::make_shared<cache::DiskCache>(directory, blockSize, blockCount);
        if (!replacement->IsValid())
            replacement.reset();
    }
    WaitAndDelete(RunTask(nullptr, [this, replacement]() -> uint32_t {
        std::lock_guard<std::mutex> cacheGuard(m_state->cacheLock);
        m_state->diskCache = replacement;
        return kError_None;
    }));
}

std::unique_ptr<plat::File> Scheduler::Resolve(const std::string& path, uint32_t openFlags)
{
    return GetMedia()->Open(path, openFlags);
}

// @func 0x005FC1BC fios::Scheduler::AddOverlay
uint32_t Scheduler::AddOverlay(const char* logicalPath, Media* media, const char* physicalPath, int32_t* outId)
{
    return m_state->overlay->Add(logicalPath, media, physicalPath, outId);
}

// @func 0x005F98B8 fios::Scheduler::RemoveOverlay
uint32_t Scheduler::RemoveOverlay(int32_t id)
{
    return m_state->overlay->Remove(id);
}

// ---------------------------------------------------------------------------
// Op
// ---------------------------------------------------------------------------

bool Op::IsDone() const
{
    std::lock_guard<std::mutex> guard(m_scheduler->m_state->lock);
    return m_done;
}

uint32_t Op::Error() const
{
    std::lock_guard<std::mutex> guard(m_scheduler->m_state->lock);
    return m_error;
}

// @func 0x005F8AF4 fios::Op::GetFulfilledSize
uint64_t Op::FulfilledSize() const
{
    std::lock_guard<std::mutex> guard(m_scheduler->m_state->lock);
    return m_fulfilled;
}

} // namespace ape::fios

// openTIT - PC file I/O scheduler (stands in for Sony's FIOS). See Fios.h.
#include "ape/file/Fios.h"

#include "ape/file/FiosCache.h"
#include "ape/file/FiosStatics.h"
#include "ape/file/FiosTrace.h"
#include "platform/Platform.h"

#include <algorithm>
#include <condition_variable>
#include <cstdlib>
#include <mutex>
#include <thread>
#include <vector>

namespace ape::fios {

uint64_t DeadlineIn(uint64_t milliseconds)
{
    return plat::GetSystemTimeUsec() + milliseconds * 1000;
}

// @func 0x005E7E1C fios::Allocate
// NOTE: the console routes this through the allocator object the game
// handed to FIOS; the flags only select the memory pool there.
void* Allocate(size_t size, uint32_t flags, size_t alignment)
{
    (void)flags;
    if (alignment < alignof(std::max_align_t))
        alignment = alignof(std::max_align_t);
    // aligned_alloc wants a size that is a multiple of the alignment.
    const size_t rounded = ((size ? size : 1) + alignment - 1) / alignment * alignment;
    return std::aligned_alloc(alignment, rounded);
}

// @func 0x005E7D50 fios::Free
// NOTE: the console passes the allocation's flags and alignment back to the
// allocator object; the PC heap needs neither.
void Free(void* memory)
{
    std::free(memory);
}

// ---------------------------------------------------------------------------
// Media
// ---------------------------------------------------------------------------

// @func 0x005F716C fios::media::media
Media::Media(const char* name) : m_name(name ? name : "")
{
}

// @func 0x005F7BC4 fios::media::~media
// @func 0x005F7D3C fios::media::~media
// @func 0x005F7A2C fios::media::~media (deleting)
Media::~Media()
{
    Unregister();
}

// @func 0x007B04E4 fios::media::mount
void Media::Mount()
{
    if (m_lower)
        m_lower->Mount();
    Register();
}

// @func 0x005F7880 fios::media::getScheduler
Scheduler* Media::GetScheduler() const
{
    for (const Media* layer = this; layer; layer = layer->m_upper) {
        std::lock_guard<std::mutex> guard(layer->m_objectLock);
        if (layer->m_scheduler)
            return layer->m_scheduler;
    }
    return nullptr;
}

void Media::SetScheduler(Scheduler* scheduler)
{
    std::lock_guard<std::mutex> guard(m_objectLock);
    m_scheduler = scheduler;
}

// @func 0x005F8040 fios::media::setCallback
void Media::SetCallback(MediaCallback callback, void* context, MediaCallback* oldCallback, void** oldContext)
{
    std::lock_guard<std::mutex> guard(m_objectLock);
    if (oldCallback)
        *oldCallback = m_callback;
    if (oldContext)
        *oldContext = m_callbackContext;
    m_callback = callback;
    m_callbackContext = context;
}

// @func 0x005F775C fios::media::getCallback
MediaCallback Media::GetCallback(void** context) const
{
    std::lock_guard<std::mutex> guard(m_objectLock);
    if (context)
        *context = m_callbackContext;
    return m_callback;
}

// @func 0x005F77E4 fios::media::invokeCallback
int32_t Media::InvokeCallback(uint8_t event, void* param)
{
    void* context = nullptr;
    const MediaCallback callback = GetCallback(&context);
    if (!callback)
        return int32_t(kError_BadCallback);
    return callback(context, this, event, param);
}

// @func 0x005F7F68 fios::media::addToMediaList
void Media::Register()
{
    RegisterMedia(this);
}

// @func 0x005F7928 fios::media::removeFromMediaList
void Media::Unregister()
{
    UnregisterMedia(this);
}

// @func 0x005F76F4 fios::media::getFirstMedia
Media* Media::FirstRegistered()
{
    Statics& s = GetStatics();
    std::lock_guard<std::mutex> guard(s.mediaListLock);
    return s.mediaList.empty() ? nullptr : s.mediaList.front();
}

Media* Media::NextRegistered() const
{
    Statics& s = GetStatics();
    std::lock_guard<std::mutex> guard(s.mediaListLock);
    auto it = std::find(s.mediaList.begin(), s.mediaList.end(), this);
    if (it == s.mediaList.end() || ++it == s.mediaList.end())
        return nullptr;
    return *it;
}

void Media::AttachLower(Media* lower)
{
    m_lower = lower;
    if (lower)
        lower->m_upper = this;
}

void Media::DetachLower()
{
    if (m_lower)
        m_lower->m_upper = nullptr;
    m_lower = nullptr;
}

// @func 0x005F7354 fios::mediafilter::mediafilter
MediaLayer::MediaLayer(const char* name, Media* lower) : Media(name)
{
    AttachLower(lower);
}

// @func 0x005F7F18 fios::mediafilter::~mediafilter
// @func 0x005F7F40 fios::mediafilter::~mediafilter
// @func 0x005F7EB4 fios::mediafilter::~mediafilter (deleting)
MediaLayer::~MediaLayer()
{
    DetachLower();
}

std::unique_ptr<plat::File> MediaLayer::Open(const std::string& path, uint32_t openFlags)
{
    return Lower() ? Lower()->Open(path, openFlags) : nullptr;
}

// @func 0x00606834 fios::HostMedia::HostMedia
// The console's ps3media: a cellFs file system rooted at a mount directory
// (its locks and descriptor tables have no PC counterpart).
// The console also installs the ps3media event callback here.
HostMedia::HostMedia(const char* root) : Media("ps3media"), m_root(root ? root : "")
{
    while (!m_root.empty() && (m_root.back() == '/' || m_root.back() == '\\'))
        m_root.pop_back();
}

std::unique_ptr<plat::File> HostMedia::Open(const std::string& path, uint32_t openFlags)
{
    std::string full = m_root;
    if (path.empty() || (path.front() != '/' && path.front() != '\\'))
        full += '/';
    full += path;
    const plat::File::Mode mode = (openFlags & kOpen_Write) ? plat::File::Mode::Write : plat::File::Mode::Read;
    return plat::File::Open(full.c_str(), mode);
}

namespace {

// The default media: game paths as the platform layer maps them.
class PlatformMedia : public Media {
public:
    std::unique_ptr<plat::File> Open(const std::string& path, uint32_t openFlags) override
    {
        const plat::File::Mode mode = (openFlags & kOpen_Write) ? plat::File::Mode::Write : plat::File::Mode::Read;
        return plat::File::Open(path.c_str(), mode);
    }
};

struct Overlay {
    int32_t id;
    std::string logical;
    std::string physical;
    Media* media;
};

bool HasPrefix(const std::string& path, const std::string& prefix)
{
    if (prefix.empty() || prefix == "/")
        return true;
    if (path.compare(0, prefix.size(), prefix) != 0)
        return false;
    return path.size() == prefix.size() || path[prefix.size()] == '/' || prefix.back() == '/';
}

} // namespace

uint64_t FileHandle::Size() const
{
    return m_file ? uint64_t(std::max<int64_t>(0, m_file->Size())) : 0;
}

// ---------------------------------------------------------------------------
// Scheduler
// ---------------------------------------------------------------------------

struct Scheduler::State {
    std::mutex lock;
    std::condition_variable wake;      // work queued / shutting down
    std::condition_variable finished;  // an operation completed
    std::vector<Op*> queue;
    Op* running = nullptr;
    uint64_t nextSequence = 0;
    bool quit = false;
    std::thread worker;

    std::mutex overlayLock;
    std::vector<Overlay> overlays;
    PlatformMedia defaultMedia;
    std::shared_ptr<cache::BlockCache> cache;   // replaced only on the I/O thread

};

// @func 0x005FC90C fios::Scheduler::GetDefault
Scheduler* Scheduler::GetDefault()
{
    static Scheduler s_scheduler;
    Scheduler*& slot = GetStatics().schedulers[0];
    if (!slot)
        slot = &s_scheduler;
    return slot;
}

Scheduler::Scheduler() : m_state(std::make_unique<State>())
{
    m_state->worker = std::thread([this] { Run(); });
}

Scheduler::~Scheduler()
{
    {
        std::lock_guard<std::mutex> guard(m_state->lock);
        m_state->quit = true;
        for (Op* op : m_state->queue) {
            op->m_cancelled = true;
            op->m_done = true;
            op->m_error = kError_Cancelled;
        }
        m_state->queue.clear();
    }
    m_state->wake.notify_all();
    if (m_state->worker.joinable())
        m_state->worker.join();
}

Op* Scheduler::Submit(Op* op, const OpAttributes* attr)
{
    if (attr)
        op->m_attr = *attr;
    {
        std::lock_guard<std::mutex> guard(m_state->lock);
        op->m_sequence = m_state->nextSequence++;
        m_state->queue.push_back(op);
    }
    m_state->wake.notify_one();
    return op;
}

// @func 0x005FEF14 fios::Scheduler::OpenFile
Op* Scheduler::OpenFile(const OpAttributes* attr, const char* path, uint32_t openFlags, FileHandle** outHandle)
{
    Op* op = new Op();
    op->m_kind = Op::Kind::Open;
    op->m_path = path ? path : "";
    op->m_openFlags = openFlags;
    op->m_outHandle = outHandle;
    if (outHandle)
        *outHandle = nullptr;
    return Submit(op, attr);
}

// @func 0x00603514 fios::Scheduler::ReadFile
Op* Scheduler::ReadFile(const OpAttributes* attr, FileHandle* handle, void* dst, uint64_t offset, uint64_t size)
{
    Op* op = new Op();
    op->m_kind = Op::Kind::Read;
    op->m_handle = handle;
    op->m_dst = dst;
    op->m_offset = offset;
    op->m_requested = size;
    return Submit(op, attr);
}

// @func 0x006001D4 fios::Scheduler::CloseFile
Op* Scheduler::CloseFile(const OpAttributes* attr, FileHandle* handle)
{
    Op* op = new Op();
    op->m_kind = Op::Kind::Close;
    op->m_handle = handle;
    return Submit(op, attr);
}

Op* Scheduler::RunTask(const OpAttributes* attr, std::function<uint32_t()> task)
{
    Op* op = new Op();
    op->m_kind = Op::Kind::Task;
    op->m_task = std::move(task);
    return Submit(op, attr);
}

bool Scheduler::IsIoThread() const
{
    return std::this_thread::get_id() == m_state->worker.get_id();
}

void Scheduler::WaitOp(Op* op)
{
    std::unique_lock<std::mutex> guard(m_state->lock);
    m_state->finished.wait(guard, [op] { return op->m_done; });
}

// @func 0x005FE784 fios::Scheduler::DeleteOp
// A queued operation is cancelled; one being served is waited for.
void Scheduler::DeleteOp(Op* op)
{
    if (!op)
        return;
    {
        std::unique_lock<std::mutex> guard(m_state->lock);
        if (m_state->running == op && std::this_thread::get_id() == m_state->worker.get_id()) {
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
    }
    // A cancelled close still releases its file.
    if (op->m_kind == Op::Kind::Close && op->m_cancelled)
        delete op->m_handle;
    delete op;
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

void Scheduler::Run()
{
    for (;;) {
        Op* op = nullptr;
        {
            std::unique_lock<std::mutex> guard(m_state->lock);
            m_state->wake.wait(guard, [this] { return m_state->quit || !m_state->queue.empty(); });
            if (m_state->quit)
                return;
            auto best = std::min_element(m_state->queue.begin(), m_state->queue.end(), &Scheduler::ServeBefore);
            op = *best;
            m_state->queue.erase(best);
            m_state->running = op;
        }
        Execute(op);
        if (op->m_attr.callback)
            op->m_attr.callback(op->m_attr.callbackContext, op, kOpEvent_Completed);
        bool release = false;
        {
            std::lock_guard<std::mutex> guard(m_state->lock);
            op->m_done = true;
            m_state->running = nullptr;
            release = op->m_deleteRequested;
        }
        if (release)
            delete op;
        m_state->finished.notify_all();
    }
}

void Scheduler::Execute(Op* op)
{
    if (trace::IsEnabled()) {
        const int32_t id = int32_t(op->m_sequence);
        if (op->m_kind == Op::Kind::Read)
            trace::IoAtOffset(id, trace::PhaseExecute(), op->m_offset,
                              op->m_handle ? op->m_handle->m_path.c_str() : "");
        else
            trace::IoText(id, trace::PhaseExecute(),
                          op->m_kind == Op::Kind::Open ? op->m_path.c_str()
                                                       : (op->m_handle ? op->m_handle->m_path.c_str() : ""));
    }
    switch (op->m_kind) {
    case Op::Kind::Open: {
        std::unique_ptr<plat::File> file = Resolve(op->m_path, op->m_openFlags);
        if (!file) {
            op->m_error = kError_BadPath;
            return;
        }
        auto* handle = new FileHandle();
        handle->m_path = op->m_path;
        handle->m_file = std::move(file);
        if (op->m_outHandle)
            *op->m_outHandle = handle;
        op->m_error = kError_None;
        return;
    }
    case Op::Kind::Read: {
        FileHandle* handle = op->m_handle;
        if (!handle || !handle->m_file) {
            op->m_error = kError_BadHandle;
            return;
        }
        plat::File* file = handle->m_file.get();
        auto fill = [file](uint64_t offset, void* dst, size_t length) -> size_t {
            if (!file->Seek(int64_t(offset), 0))
                return 0;
            return file->Read(dst, length);
        };
        // Only the I/O thread reads, so the cache cannot change under us.
        cache::BlockCache* blockCache = m_state->cache.get();
        const size_t got = blockCache
            ? blockCache->Read(handle->m_path.c_str(), 0, file->Size(), op->m_offset, op->m_dst, op->m_requested,
                               uint16_t(op->m_attr.opFlags), fill)
            : fill(op->m_offset, op->m_dst, size_t(op->m_requested));
        {
            std::lock_guard<std::mutex> guard(m_state->lock);
            op->m_fulfilled = got;
        }
        op->m_error = got == op->m_requested ? kError_None : kError_EOF;
        return;
    }
    case Op::Kind::Close:
        if (!op->m_handle) {
            op->m_error = kError_BadHandle;
            return;
        }
        delete op->m_handle;
        op->m_handle = nullptr;
        op->m_error = kError_None;
        return;
    case Op::Kind::Task:
        op->m_error = op->m_task ? op->m_task() : kError_BadParam;
        return;
    }
}

void Scheduler::SetCache(uint32_t blockSize, int blockCount)
{
    // Swapped on the I/O thread so no read is using the old cache.
    auto replacement = std::shared_ptr<cache::BlockCache>(
        blockCount > 0 && blockSize > 0 ? new cache::BlockCache(blockSize, blockCount) : nullptr);
    Op* op = RunTask(nullptr, [this, replacement]() -> uint32_t {
        m_state->cache = replacement;
        return kError_None;
    });
    WaitOp(op);
    DeleteOp(op);
}

std::unique_ptr<plat::File> Scheduler::Resolve(const std::string& path, uint32_t openFlags)
{
    {
        std::lock_guard<std::mutex> guard(m_state->overlayLock);
        for (auto it = m_state->overlays.rbegin(); it != m_state->overlays.rend(); ++it) {
            if (!HasPrefix(path, it->logical))
                continue;
            std::string rest = path.substr(it->logical == "/" ? 0 : it->logical.size());
            std::string mapped = it->physical;
            if (!mapped.empty() && mapped.back() == '/' && !rest.empty() && rest.front() == '/')
                mapped.pop_back();
            if (auto file = it->media->Open(mapped + rest, openFlags))
                return file;
        }
    }
    return m_state->defaultMedia.Open(path, openFlags);
}

// @func 0x005FC1BC fios::Scheduler::AddOverlay
uint32_t Scheduler::AddOverlay(const char* logicalPath, Media* media, const char* physicalPath, int32_t* outId)
{
    if (!logicalPath || !media || !physicalPath)
        return kError_BadParam;
    std::lock_guard<std::mutex> guard(m_state->overlayLock);
    Overlay overlay{ ++GetStatics().lastOverlayId, logicalPath, physicalPath, media };
    m_state->overlays.push_back(overlay);
    if (outId)
        *outId = overlay.id;
    return kError_None;
}

// @func 0x005F98B8 fios::Scheduler::RemoveOverlay
uint32_t Scheduler::RemoveOverlay(int32_t id)
{
    std::lock_guard<std::mutex> guard(m_state->overlayLock);
    auto it = std::find_if(m_state->overlays.begin(), m_state->overlays.end(),
                           [id](const Overlay& o) { return o.id == id; });
    if (it == m_state->overlays.end())
        return kError_BadParam;
    m_state->overlays.erase(it);
    return kError_None;
}

// ---------------------------------------------------------------------------
// Op
// ---------------------------------------------------------------------------

bool Op::IsDone() const
{
    std::lock_guard<std::mutex> guard(Scheduler::GetDefault()->m_state->lock);
    return m_done;
}

uint32_t Op::Error() const
{
    std::lock_guard<std::mutex> guard(Scheduler::GetDefault()->m_state->lock);
    return m_error;
}

// @func 0x005F8AF4 fios::Op::GetFulfilledSize
uint64_t Op::FulfilledSize() const
{
    std::lock_guard<std::mutex> guard(Scheduler::GetDefault()->m_state->lock);
    return m_fulfilled;
}

} // namespace ape::fios

// openTIT - PC file I/O scheduler (stands in for Sony's FIOS). See Fios.h.
#include "ape/file/Fios.h"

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

// @func 0x00606834 fios::HostMedia::HostMedia
// The console's ps3media: a cellFs file system rooted at a mount directory
// (its locks and descriptor tables have no PC counterpart).
HostMedia::HostMedia(const char* root) : m_root(root ? root : "")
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
    int32_t nextOverlayId = 1;
    PlatformMedia defaultMedia;

};

// @func 0x005FC90C fios::Scheduler::GetDefault
Scheduler* Scheduler::GetDefault()
{
    static Scheduler s_scheduler;
    return &s_scheduler;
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
        if (!handle->m_file->Seek(int64_t(op->m_offset), 0)) {
            op->m_error = kError_EOF;
            return;
        }
        const size_t got = handle->m_file->Read(op->m_dst, size_t(op->m_requested));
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
    Overlay overlay{ m_state->nextOverlayId++, logicalPath, physicalPath, media };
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

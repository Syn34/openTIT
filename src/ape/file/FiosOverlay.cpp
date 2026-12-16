// openTIT - FIOS overlay layer. See FiosOverlay.h.
#include "ape/file/FiosOverlay.h"

#include "ape/file/FiosStatics.h"
#include "ape/file/FiosTrace.h"
#include "platform/Platform.h"

#include <algorithm>
#include <mutex>

namespace ape::fios {

namespace {

// A file that lives on another scheduler: reads are read operations on it,
// the handle is closed through it when the file goes away.
class ForwardedFile : public plat::File {
public:
    ForwardedFile(Scheduler* scheduler, FileHandle* handle) : m_scheduler(scheduler), m_handle(handle) {}
    ~ForwardedFile() override
    {
        OpAttributes attr;
        attr.opFlags = kOpFlag_Overlay;
        m_scheduler->WaitAndDelete(m_scheduler->CloseFile(&attr, m_handle));
    }

    size_t Read(void* dst, size_t bytes) override
    {
        OpAttributes attr;
        attr.opFlags = kOpFlag_Overlay;
        Op* op = m_scheduler->ReadFile(&attr, m_handle, dst, uint64_t(m_position), bytes);
        m_scheduler->WaitOp(op);
        const uint64_t got = op->FulfilledSize();
        m_scheduler->DeleteOp(op);
        m_position += int64_t(got);
        return size_t(got);
    }
    size_t Write(const void*, size_t) override { return 0; }
    bool Seek(int64_t offset, int whence) override
    {
        const int64_t base = whence == 1 ? m_position : whence == 2 ? Size() : 0;
        if (base + offset < 0)
            return false;
        m_position = base + offset;
        return true;
    }
    int64_t Tell() const override { return m_position; }
    int64_t Size() const override { return int64_t(m_handle->Size()); }

private:
    Scheduler* m_scheduler;
    FileHandle* m_handle;
    int64_t m_position = 0;
};

bool IsRootPrefix(const std::string& prefix)
{
    return prefix.empty() || prefix == "/";
}

} // namespace

// @func 0x005F978C fios::overlay::overlay
// The console allocates the overlay table and its two locks here.
OverlayLayer::OverlayLayer(Media* lower) : MediaLayer("overlay", lower)
{
}

// @func 0x005F9B80 fios::overlay::~overlay
// @func 0x005F99A0 fios::overlay::~overlay (deleting)
// Overlays still installed lose their target schedulers with the layer.
OverlayLayer::~OverlayLayer()
{
    std::unique_lock<std::shared_mutex> guard(m_overlayLock);
    for (Overlay& overlay : m_overlays) {
        if (overlay.ownsScheduler)
            Scheduler::Destroy(overlay.scheduler);
    }
    m_overlays.clear();
}

uint32_t OverlayLayer::Add(const char* logicalPath, Media* media, const char* physicalPath, int32_t* outId)
{
    if (!logicalPath || !media || !physicalPath)
        return kError_BadParam;
    Scheduler* target = media->GetScheduler();
    const bool created = target == nullptr;
    if (!target)
        target = Scheduler::CreateForMedia(media);
    if (!target)
        return kError_NoMem;
    std::unique_lock<std::shared_mutex> guard(m_overlayLock);
    Overlay overlay;
    overlay.id = ++GetStatics().lastOverlayId;
    overlay.logical = logicalPath;
    overlay.physical = physicalPath;
    overlay.media = media;
    overlay.scheduler = target;
    overlay.ownsScheduler = created;   // torn down with the overlay
    m_overlays.push_back(std::move(overlay));
    if (outId)
        *outId = m_overlays.back().id;
    return kError_None;
}

uint32_t OverlayLayer::Remove(int32_t id)
{
    Overlay removed;
    {
        std::unique_lock<std::shared_mutex> guard(m_overlayLock);
        const int index = FindIndex(id);
        if (index < 0)
            return kError_BadParam;
        removed = m_overlays[size_t(index)];
        m_overlays.erase(m_overlays.begin() + index);
    }
    if (removed.ownsScheduler)
        Scheduler::Destroy(removed.scheduler);
    return kError_None;
}

bool OverlayLayer::Empty() const
{
    std::shared_lock<std::shared_mutex> guard(m_overlayLock);
    return m_overlays.empty();
}

// @func 0x005F9048 fios::overlay::findOverlayIndex
int OverlayLayer::FindIndex(int32_t id) const
{
    for (size_t i = 0; i < m_overlays.size(); ++i) {
        if (m_overlays[i].id == id)
            return int(i);
    }
    return -1;
}

// @func 0x005F913C fios::overlay::translatePath
// A root overlay takes every path; otherwise the path must start with the
// logical prefix followed by '/' or its end. The rest is appended to the
// physical path.
bool OverlayLayer::TranslatePath(const Overlay& overlay, const std::string& path, std::string& out)
{
    size_t restStart = 0;
    if (!IsRootPrefix(overlay.logical)) {
        const std::string& prefix = overlay.logical;
        if (path.compare(0, prefix.size(), prefix) != 0)
            return false;
        if (path.size() > prefix.size() && path[prefix.size()] != '/' && prefix.back() != '/')
            return false;
        restStart = prefix.size();
    }
    std::string rest = path.substr(restStart);
    out = overlay.physical;
    if (!out.empty() && out.back() == '/' && !rest.empty() && rest.front() == '/')
        out.pop_back();
    else if (!out.empty() && out.back() != '/' && !rest.empty() && rest.front() != '/')
        out += '/';
    out += rest;
    return true;
}

// @func 0x005F9288 fios::overlay::executeOnScheduler
// Each media request becomes the matching operation on the overlay's
// scheduler (marked as issued by an overlay), and the layer waits for it.
uint32_t OverlayLayer::Forward(const Overlay& overlay, MediaRequest& request)
{
    Scheduler* scheduler = overlay.scheduler;
    if (!scheduler) {
        request.error = kError_BadParam;
        return request.error;
    }
    OpAttributes attr;
    attr.opFlags = kOpFlag_Overlay;
    const char* path = request.path.c_str();
    switch (request.kind) {
    case OpKind::Open: {
        FileHandle* handle = nullptr;
        request.error = scheduler->WaitAndDelete(scheduler->OpenFile(&attr, path, request.openFlags, &handle));
        if (request.error == kError_None && request.outFile)
            *request.outFile = std::make_unique<ForwardedFile>(scheduler, handle);
        break;
    }
    case OpKind::Stat:
        request.error = scheduler->WaitAndDelete(scheduler->StatFile(&attr, path, request.outStat));
        break;
    case OpKind::ReadDir:
        request.error = scheduler->WaitAndDelete(scheduler->ReadDirectory(&attr, path, request.index, request.outEntry));
        break;
    case OpKind::CreateDir:
        request.error = scheduler->WaitAndDelete(scheduler->MakeDirectory(&attr, path));
        break;
    case OpKind::Unlink:
        request.error = scheduler->WaitAndDelete(scheduler->UnlinkFile(&attr, path));
        break;
    default:
        request.error = kError_BadParam;
        break;
    }
    return request.error;
}

uint32_t OverlayLayer::ExecuteBelow(MediaRequest& request)
{
    Media* lower = Lower();
    if (!lower)
        return request.error = kError_BadPath;
    switch (request.kind) {
    case OpKind::Open: {
        std::unique_ptr<plat::File> file = lower->Open(request.path, request.openFlags);
        request.error = file ? kError_None : kError_BadPath;
        if (file && request.outFile)
            *request.outFile = std::move(file);
        break;
    }
    case OpKind::Stat: request.error = lower->Stat(request.path, *request.outStat); break;
    case OpKind::ReadDir: request.error = lower->ReadDirEntry(request.path, request.index, *request.outEntry); break;
    case OpKind::CreateDir: request.error = lower->MakeDirectory(request.path); break;
    case OpKind::Unlink: request.error = lower->Unlink(request.path); break;
    default: request.error = kError_BadParam; break;
    }
    return request.error;
}

// @func 0x005FA300 fios::overlay::resolveAndExecute
// Overlays are searched newest first; the first one that has the path
// answers (a not-found result moves on to the next). With tracing on, each
// step is reported as overlay-none / overlay-search / overlay-found /
// overlay-empty.
uint32_t OverlayLayer::Dispatch(MediaRequest& request, int32_t opId)
{
    const std::string logical = request.path;
    {
        std::shared_lock<std::shared_mutex> guard(m_overlayLock);
        if (m_overlays.empty()) {
            if (trace::IsEnabled())
                trace::Event(opId, "overlay-none", "", logical.c_str());
        }
        for (auto it = m_overlays.rbegin(); it != m_overlays.rend(); ++it) {
            std::string physical;
            if (!TranslatePath(*it, logical, physical))
                continue;
            if (trace::IsEnabled())
                trace::Event(opId, "overlay-search", it->media->Name().c_str(), physical.c_str());
            request.path = physical;
            const uint32_t error = Forward(*it, request);
            if (error != kError_BadPath) {
                if (trace::IsEnabled())
                    trace::Event(opId, "overlay-found", it->media->Name().c_str(), physical.c_str());
                return error;
            }
        }
        if (!m_overlays.empty() && trace::IsEnabled())
            trace::Event(opId, "overlay-empty", "", logical.c_str());
    }
    request.path = logical;
    return ExecuteBelow(request);
}

std::unique_ptr<plat::File> OverlayLayer::Open(const std::string& path, uint32_t openFlags)
{
    std::unique_ptr<plat::File> file;
    MediaRequest request;
    request.kind = OpKind::Open;
    request.path = path;
    request.openFlags = openFlags;
    request.outFile = &file;
    Dispatch(request, -1);
    return file;
}

uint32_t OverlayLayer::Stat(const std::string& path, StatInfo& out)
{
    MediaRequest request;
    request.kind = OpKind::Stat;
    request.path = path;
    request.outStat = &out;
    return Dispatch(request, -1);
}

// NOTE: the console merges the listings of every overlay that has the
// directory (under readdir_rwlock); here the first one that has it answers.
uint32_t OverlayLayer::ReadDirEntry(const std::string& path, uint32_t index, DirEntry& out)
{
    std::shared_lock<std::shared_mutex> guard(m_readdirLock);
    MediaRequest request;
    request.kind = OpKind::ReadDir;
    request.path = path;
    request.index = index;
    request.outEntry = &out;
    return Dispatch(request, -1);
}

uint32_t OverlayLayer::MakeDirectory(const std::string& path)
{
    MediaRequest request;
    request.kind = OpKind::CreateDir;
    request.path = path;
    return Dispatch(request, -1);
}

uint32_t OverlayLayer::Unlink(const std::string& path)
{
    MediaRequest request;
    request.kind = OpKind::Unlink;
    request.path = path;
    return Dispatch(request, -1);
}

std::string OverlayLayer::ResolveName(const std::string& path, int32_t opId)
{
    std::shared_lock<std::shared_mutex> guard(m_overlayLock);
    for (auto it = m_overlays.rbegin(); it != m_overlays.rend(); ++it) {
        std::string physical;
        if (!TranslatePath(*it, path, physical))
            continue;
        StatInfo stat;
        MediaRequest request;
        request.kind = OpKind::Stat;
        request.path = physical;
        request.outStat = &stat;
        if (Forward(*it, request) == kError_None) {
            if (trace::IsEnabled())
                trace::Event(opId, "overlay-found", it->media->Name().c_str(), physical.c_str());
            return it->media->Name() + ":" + physical;
        }
    }
    return (Lower() ? Lower()->Name() : std::string()) + ":" + path;
}

} // namespace ape::fios

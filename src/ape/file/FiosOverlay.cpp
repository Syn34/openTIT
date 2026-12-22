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

// @func 0x005F90BC fios::overlay::isValidOverlayType
bool OverlayLayer::IsValidType(uint32_t type)
{
    switch (type & ~1u) {
    case 0x00: case 0x04: case 0x08: case 0x10: case 0x20:
        return true;
    default:
        return false;
    }
}

uint32_t OverlayLayer::Add(const char* logicalPath, Media* media, const char* physicalPath, int32_t* outId,
                           uint32_t type)
{
    if (!logicalPath || !media || !physicalPath || !IsValidType(type))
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
    overlay.type = type;
    m_overlays.push_back(std::move(overlay));
    if (outId)
        *outId = m_overlays.back().id;
    guard.unlock();
    ReleaseDirectoryListings(false);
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
bool OverlayLayer::TranslatePath(const Overlay& overlay, const std::string& requested, std::string& out)
{
    std::string path;
    if (!CollapsePath(requested, path))
        return false;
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
uint32_t OverlayLayer::Forward(const Overlay& overlay, OverlayRequest& request)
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

// @func 0x005F9D44 fios::overlay::executeOnMedia
// The console wraps an open in a file record of its own before handing the
// request to the media; here the media's plat::File is that record.
uint32_t OverlayLayer::ExecuteOnMedia(Media* media, OverlayRequest& request, const OpAttributes* attr)
{
    if (!media)
        return request.error = kError_BadPath;
    const OpAttributes saved = request.attr;
    if (attr)
        request.attr = *attr;
    switch (request.kind) {
    case OpKind::Open: {
        std::unique_ptr<plat::File> file = media->Open(request.path, request.openFlags);
        request.error = file ? kError_None : kError_BadPath;
        if (file && request.outFile)
            *request.outFile = std::move(file);
        break;
    }
    case OpKind::Stat: request.error = media->Stat(request.path, *request.outStat); break;
    case OpKind::ReadDir: request.error = media->ReadDirEntry(request.path, request.index, *request.outEntry); break;
    case OpKind::CreateDir: request.error = media->MakeDirectory(request.path); break;
    case OpKind::Unlink: request.error = media->Unlink(request.path); break;
    default: request.error = kError_BadParam; break;
    }
    request.attr = saved;
    return request.error;
}

uint32_t OverlayLayer::ExecuteBelow(OverlayRequest& request)
{
    return ExecuteOnMedia(Lower(), request);
}

// @func 0x005FA0D8 fios::overlay::execute
uint32_t OverlayLayer::Execute(OverlayRequest& request, Scheduler* scheduler, Media* media)
{
    if (scheduler) {
        Overlay target;
        target.scheduler = scheduler;
        target.media = media;
        return Forward(target, request);
    }
    if (media)
        return ExecuteOnMedia(media, request);
    return ExecuteBelow(request);
}

// @func 0x005FA1C8 fios::overlay::statOnTarget
uint32_t OverlayLayer::StatOnTarget(Scheduler* scheduler, Media* media, const std::string& physicalPath, StatInfo& out)
{
    OverlayRequest request;
    request.kind = OpKind::Stat;
    request.path = physicalPath;
    request.outStat = &out;
    return Execute(request, scheduler, media);
}

// @func 0x005FA77C fios::overlay::executeBroadcast
// Path requests go through Dispatch; only path-less ones reach every overlay.
uint32_t OverlayLayer::Broadcast(OverlayRequest& request)
{
    if (!request.path.empty())
        return Dispatch(request, -1);
    {
        std::shared_lock<std::shared_mutex> guard(m_overlayLock);
        for (const Overlay& overlay : m_overlays) {
            OverlayRequest copy = request;
            Execute(copy, nullptr, overlay.media);
        }
    }
    return ExecuteBelow(request);
}

// @func 0x005FA300 fios::overlay::resolveAndExecute
// Overlays are searched newest first; the first one that has the path
// answers (a not-found result moves on to the next). With tracing on, each
// step is reported as overlay-none / overlay-search / overlay-found /
// overlay-empty.
uint32_t OverlayLayer::Dispatch(OverlayRequest& request, int32_t opId)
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
    OverlayRequest request;
    request.kind = OpKind::Open;
    request.path = path;
    request.openFlags = openFlags;
    request.outFile = &file;
    Dispatch(request, -1);
    return file;
}

uint32_t OverlayLayer::Stat(const std::string& path, StatInfo& out)
{
    OverlayRequest request;
    request.kind = OpKind::Stat;
    request.path = path;
    request.outStat = &out;
    return Dispatch(request, -1);
}

uint32_t OverlayLayer::ReadDirEntry(const std::string& path, uint32_t index, DirEntry& out)
{
    OverlayRequest request;
    request.kind = OpKind::ReadDir;
    request.path = path;
    request.index = index;
    request.outEntry = &out;
    return ExecuteRequest(request, -1);
}

// @func 0x005FBE10 fios::overlay::executeIOP
uint32_t OverlayLayer::ExecuteRequest(OverlayRequest& request, int32_t opId)
{
    if (request.path.empty())
        return Broadcast(request);
    if (request.kind == OpKind::ReadDir && request.outEntry)
        return request.error = ReadMergedDirEntry(request.path, request.index, *request.outEntry, opId);
    return Dispatch(request, opId);
}

// @func 0x005FAB4C fios::overlay::readMergedDirectory
// Index 0 builds the listing (overlays newest first, then the media below;
// a name already seen is skipped); later indices read the stored one.
uint32_t OverlayLayer::ReadMergedDirEntry(const std::string& path, uint32_t index, DirEntry& out, int32_t opId)
{
    std::unique_lock<std::shared_mutex> guard(m_readdirLock);
    auto found = std::find_if(m_listings.begin(), m_listings.end(), [&](const Listing& l) { return l.path == path; });
    if (index == 0 || found == m_listings.end()) {
        Listing listing;
        listing.path = path;
        bool any = false;
        auto collect = [&](auto&& readEntry) {
            for (uint32_t i = 0;; ++i) {
                DirEntry entry;
                const uint32_t error = readEntry(i, entry);
                if (error == kError_EOF)
                    any = true;   // the directory exists, it just ended
                if (error != kError_None)
                    break;
                any = true;
                const bool seen = std::any_of(listing.entries.begin(), listing.entries.end(),
                                              [&](const DirEntry& e) { return e.name == entry.name; });
                if (!seen)
                    listing.entries.push_back(std::move(entry));
            }
        };
        {
            std::shared_lock<std::shared_mutex> overlays(m_overlayLock);
            for (auto it = m_overlays.rbegin(); it != m_overlays.rend(); ++it) {
                std::string physical;
                if (!TranslatePath(*it, path, physical))
                    continue;
                if (trace::IsEnabled())
                    trace::Event(opId, "overlay-search", it->media->Name().c_str(), physical.c_str());
                const Overlay& overlay = *it;
                collect([&](uint32_t i, DirEntry& entry) {
                    OverlayRequest request;
                    request.kind = OpKind::ReadDir;
                    request.path = physical;
                    request.index = i;
                    request.outEntry = &entry;
                    return Forward(overlay, request);
                });
            }
        }
        collect([&](uint32_t i, DirEntry& entry) {
            OverlayRequest request;
            request.kind = OpKind::ReadDir;
            request.path = path;
            request.index = i;
            request.outEntry = &entry;
            return ExecuteBelow(request);
        });
        if (!any)
            return kError_BadPath;
        if (found != m_listings.end())
            *found = std::move(listing);
        else
            found = m_listings.insert(m_listings.end(), std::move(listing));
    }
    if (index >= found->entries.size()) {
        // Past the end: the listing is no longer needed.
        m_listings.erase(found);
        return kError_EOF;
    }
    out = found->entries[index];
    return kError_None;
}

// @func 0x005FA9BC fios::overlay::releaseDirectoryCache
void OverlayLayer::ReleaseDirectoryListings(bool locked)
{
    if (locked) {
        m_listings.clear();
        return;
    }
    std::unique_lock<std::shared_mutex> guard(m_readdirLock);
    m_listings.clear();
}

uint32_t OverlayLayer::MakeDirectory(const std::string& path)
{
    OverlayRequest request;
    request.kind = OpKind::CreateDir;
    request.path = path;
    return Dispatch(request, -1);
}

uint32_t OverlayLayer::Unlink(const std::string& path)
{
    OverlayRequest request;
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
        if (StatOnTarget(it->scheduler, it->media, physical, stat) == kError_None) {
            if (trace::IsEnabled())
                trace::Event(opId, "overlay-found", it->media->Name().c_str(), physical.c_str());
            return it->media->Name() + ":" + physical;
        }
    }
    return (Lower() ? Lower()->Name() : std::string()) + ":" + path;
}

} // namespace ape::fios

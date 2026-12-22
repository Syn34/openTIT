// openTIT - PC file I/O scheduler (stands in for Sony's FIOS). See Fios.h.
#include "ape/file/Fios.h"

#include "ape/file/FiosCache.h"
#include "ape/file/FiosHostMedia.h"
#include "ape/file/FiosPlatform.h"
#include "ape/file/FiosStatics.h"
#include "ape/file/FiosTrace.h"
#include "platform/Platform.h"
#include "platform/UserFiles.h"

#if defined(_WIN32)
#include <malloc.h>
#endif
#include <algorithm>
#include <chrono>
#include <filesystem>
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
#if defined(_WIN32)
    return _aligned_malloc(rounded, alignment);   // Windows has no aligned_alloc
#else
    return std::aligned_alloc(alignment, rounded);
#endif
}

// @func 0x005E7D50 fios::Free
// NOTE: the console passes the allocation's flags and alignment back to the
// allocator object; the PC heap needs neither.
void Free(void* memory)
{
#if defined(_WIN32)
    _aligned_free(memory);
#else
    std::free(memory);
#endif
}

Allocator& DefaultAllocator()
{
    static Allocator s_allocator;
    return s_allocator;
}

// @func 0x005FC798 fios::pathRecord::setPath
void PathRecord::SetPath(const char* source)
{
    platform::StrLCopy(path, source ? source : "", kPathCapacity);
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

// @func 0x005F8280 fios::media::setScheduler
// A media keeps the scheduler it was given first; clearing is always allowed.
void Media::SetScheduler(Scheduler* scheduler)
{
    std::lock_guard<std::mutex> guard(m_objectLock);
    if (m_scheduler && scheduler)
        return;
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

// @func 0x007B059C fios::media::isValid
bool Media::IsValid(const Media* media)
{
    return media && media->m_stamp.IsValid();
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

const char* Media::MemoryPurposeName(uint32_t) const
{
    return nullptr;
}

bool Media::IsAvailable() const
{
    return true;
}

// @func 0x007B0418 fios::mediafilter::isAvailable
// A layer is available when the media below it is.
bool MediaLayer::IsAvailable() const
{
    return Lower() ? Lower()->IsAvailable() : false;
}

// @func 0x007B03B8 fios::mediafilter::getMemoryPurposeName
const char* MediaLayer::MemoryPurposeName(uint32_t purpose) const
{
    return Lower() ? Lower()->MemoryPurposeName(purpose) : nullptr;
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
    std::unique_ptr<plat::File> file;
    MediaRequest request;
    request.command = MediaCommand::Open;
    request.path = path;
    request.openFlags = openFlags;
    request.outFile = &file;
    if (!Lower() || Lower()->Execute(request) != kError_None)
        return nullptr;
    return file;
}

// @func 0x00606834 fios::HostMedia::HostMedia
// The console's ps3media: a cellFs file system rooted at a mount directory
// (its locks and descriptor tables have no PC counterpart).
// The console also installs the ps3media event callback here.
HostMedia::HostMedia(const char* root) : Media("ps3media"), m_root(root ? root : ""), m_media(std::make_unique<hostmedia::MediaState>())
{
    while (!m_root.empty() && (m_root.back() == '/' || m_root.back() == '\\'))
        m_root.pop_back();
}

// @func 0x006071E0 fios::ps3media::~ps3media
// @func 0x00607138 fios::ps3media::~ps3media (deleting)
// The open listing and the locks go with the media's state.
HostMedia::~HostMedia() = default;

// ---------------------------------------------------------------------------
// Media requests other than open
// ---------------------------------------------------------------------------

uint32_t Media::Stat(const std::string& path, StatInfo& out)
{
    std::unique_ptr<plat::File> file = Open(path, kOpen_Read);
    if (!file)
        return kError_BadPath;
    out = StatInfo{};
    out.size = uint64_t(std::max<int64_t>(0, file->Size()));
    return kError_None;
}

uint32_t Media::Execute(MediaRequest& request)
{
    switch (request.command) {
    case MediaCommand::Init:
        request.info->available = IsAvailable();
        ++request.info->layers;
        request.error = kError_None;
        break;
    case MediaCommand::InitTimes: request.error = kError_None; break;
    case MediaCommand::Open:
        *request.outFile = Open(request.path, request.openFlags);
        request.error = *request.outFile ? kError_None : kError_BadPath;
        break;
    case MediaCommand::Stat: request.error = Stat(request.path, *request.outStat); break;
    case MediaCommand::ReadDir:
        request.error = ReadDirEntry(request.path, uint32_t(request.offset), *request.outEntry);
        break;
    case MediaCommand::CreateDir: request.error = MakeDirectory(request.path); break;
    case MediaCommand::Unlink: request.error = Unlink(request.path); break;
    default: request.error = m_lower ? m_lower->Execute(request) : uint32_t(kError_BadParam); break;
    }
    return request.error;
}

// @func 0x007B054C fios::media::executeImmediate
uint32_t Media::ExecuteImmediate(MediaRequest& request)
{
    request.flags |= MediaRequest::kFlag_Immediate;
    return Execute(request);
}

// @func 0x005F8104 fios::media::init
uint32_t InitMedia(Media* media, MediaInfo* info)
{
    if (!Media::IsValid(media))
        return kError_BadParam;
    MediaRequest request;
    request.command = MediaCommand::Init;
    request.info = info;
    const uint32_t error = media->Execute(request);
    media->Mount();
    return error;
}

// @func 0x005F75AC fios::media::getInitialEstimates
uint32_t QueryServiceTimes(Media* media, ServiceTimes* times)
{
    if (!Media::IsValid(media))
        return kError_BadParam;
    MediaRequest request;
    request.command = MediaCommand::InitTimes;
    request.times = times;
    return media->Execute(request);
}

uint32_t Media::ReadDirEntry(const std::string&, uint32_t, DirEntry&) { return kError_BadPath; }
uint32_t Media::MakeDirectory(const std::string&) { return kError_BadPath; }
uint32_t Media::Unlink(const std::string&) { return kError_BadPath; }

uint32_t MediaLayer::Stat(const std::string& path, StatInfo& out)
{
    MediaRequest request;
    request.command = MediaCommand::Stat;
    request.path = path;
    request.outStat = &out;
    return Lower() ? Lower()->Execute(request) : uint32_t(kError_BadPath);
}

uint32_t MediaLayer::ReadDirEntry(const std::string& path, uint32_t index, DirEntry& out)
{
    MediaRequest request;
    request.command = MediaCommand::ReadDir;
    request.path = path;
    request.offset = index;
    request.outEntry = &out;
    return Lower() ? Lower()->Execute(request) : uint32_t(kError_BadPath);
}

uint32_t MediaLayer::MakeDirectory(const std::string& path)
{
    MediaRequest request;
    request.command = MediaCommand::CreateDir;
    request.path = path;
    return Lower() ? Lower()->Execute(request) : uint32_t(kError_BadPath);
}

uint32_t MediaLayer::Unlink(const std::string& path)
{
    MediaRequest request;
    request.command = MediaCommand::Unlink;
    request.path = path;
    return Lower() ? Lower()->Execute(request) : uint32_t(kError_BadPath);
}

// The console's ps3media checks its mount root with cellFsStat
// (hostmedia::RootExists, 0x006062F4).
bool HostMedia::IsAvailable() const
{
    return hostmedia::RootExists(m_root);
}

// ---------------------------------------------------------------------------
// Host file system helpers shared by the media
// ---------------------------------------------------------------------------

uint32_t StatHostPath(const std::string& hostPath, StatInfo& out)
{
    std::error_code ec;
    const std::filesystem::path fsPath = plat::HostPath(hostPath);
    const std::filesystem::file_status status = std::filesystem::status(fsPath, ec);
    if (ec || !std::filesystem::exists(status))
        return kError_BadPath;
    out = StatInfo{};
    out.isDirectory = std::filesystem::is_directory(status);
    if (!out.isDirectory)
        out.size = std::filesystem::file_size(fsPath, ec);
    const auto writeTime = std::filesystem::last_write_time(fsPath, ec);
    if (!ec) {
        // file_time_type's clock has no portable epoch: shift through "now".
        const auto asSystem = std::chrono::system_clock::now() +
            std::chrono::duration_cast<std::chrono::system_clock::duration>(
                writeTime - std::filesystem::file_time_type::clock::now());
        const auto sinceEpoch = std::chrono::duration_cast<std::chrono::seconds>(asSystem.time_since_epoch());
        out.modifiedTime = uint64_t(std::max<int64_t>(0, sinceEpoch.count()));
    }
    out.readOnly = (status.permissions() & std::filesystem::perms::owner_write) == std::filesystem::perms::none;
    return kError_None;
}

uint32_t ReadHostDirEntry(const std::string& hostPath, uint32_t index, DirEntry& out)
{
    std::error_code ec;
    std::vector<std::filesystem::directory_entry> entries;
    for (std::filesystem::directory_iterator it(plat::HostPath(hostPath), ec), end; !ec && it != end; it.increment(ec))
        entries.push_back(*it);
    if (ec)
        return kError_BadPath;
    // Directory order is not stable on every host; serve entries by name.
    std::sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) { return a.path() < b.path(); });
    if (index >= entries.size())
        return kError_EOF;
    const auto& entry = entries[index];
    out = DirEntry{};
    out.name = plat::ToUtf8(entry.path().filename());
    out.isDirectory = entry.is_directory(ec);
    if (!out.isDirectory)
        out.size = entry.file_size(ec);
    return kError_None;
}

uint32_t CreateHostDirectory(const std::string& hostPath)
{
    std::error_code ec;
    std::filesystem::create_directories(plat::HostPath(hostPath), ec);
    return ec ? uint32_t(kError_BadPath) : uint32_t(kError_None);
}

uint32_t UnlinkHostPath(const std::string& hostPath)
{
    std::error_code ec;
    return std::filesystem::remove(plat::HostPath(hostPath), ec) && !ec ? uint32_t(kError_None) : uint32_t(kError_BadPath);
}

} // namespace ape::fios

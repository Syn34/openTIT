// openTIT - FIOS overlay layer: the media filter a scheduler puts on top of
// its media stack once overlays exist. Each overlay maps a logical path
// prefix onto a physical path of another media; requests below the prefix
// go to that media's own scheduler first (newest overlay first), everything
// else (and anything the overlays do not have) to the media below.
#pragma once

#include "ape/file/Fios.h"

#include <cstdint>
#include <memory>
#include <shared_mutex>
#include <string>
#include <vector>

namespace ape::fios {

// A media request as the overlay forwards it to another scheduler.
struct MediaRequest {
    OpKind kind = OpKind::Open;
    std::string path;                       // physical path on the target
    uint32_t openFlags = 0;
    std::unique_ptr<plat::File>* outFile = nullptr;   // Open
    StatInfo* outStat = nullptr;            // Stat
    DirEntry* outEntry = nullptr;           // ReadDir
    uint32_t index = 0;                     // ReadDir
    uint32_t error = kError_InProgress;
};

class OverlayLayer : public MediaLayer {
public:
    struct Overlay {
        int32_t id = 0;
        std::string logical;     // logical prefix ("/" or "" = everything)
        std::string physical;    // where it lands on the target media
        Media* media = nullptr;
        Scheduler* scheduler = nullptr;   // the target media's scheduler
        bool ownsScheduler = false;       // created for this overlay
    };

    explicit OverlayLayer(Media* lower);
    ~OverlayLayer() override;

    uint32_t Add(const char* logicalPath, Media* media, const char* physicalPath, int32_t* outId);
    uint32_t Remove(int32_t id);
    bool Empty() const;

    std::unique_ptr<plat::File> Open(const std::string& path, uint32_t openFlags) override;
    uint32_t Stat(const std::string& path, StatInfo& out) override;
    uint32_t ReadDirEntry(const std::string& path, uint32_t index, DirEntry& out) override;
    uint32_t MakeDirectory(const std::string& path) override;
    uint32_t Unlink(const std::string& path) override;

    // Where `path` is served from: "<media name>:<physical path>".
    std::string ResolveName(const std::string& path, int32_t opId);

    // Index of overlay `id` in the table, -1 when there is none.
    int FindIndex(int32_t id) const;
    // `path` mapped through `overlay` when it lies below its logical prefix.
    static bool TranslatePath(const Overlay& overlay, const std::string& path, std::string& out);
    // Runs `request` on the overlay's scheduler and waits for it.
    static uint32_t Forward(const Overlay& overlay, MediaRequest& request);

private:
    // Runs `request` (whose path is logical) on the newest overlay that has
    // the path, else on the media below. Returns the request's error.
    uint32_t Dispatch(MediaRequest& request, int32_t opId);
    uint32_t ExecuteBelow(MediaRequest& request);

    mutable std::shared_mutex m_overlayLock;   // "overlay_rwlock"
    std::shared_mutex m_readdirLock;            // "readdir_rwlock"
    std::vector<Overlay> m_overlays;
};

} // namespace ape::fios

// openTIT - Mounts an installed content directory over the game's file
// paths (vtable 0x00B21B38, 0x10 bytes).
//
// The pre-order check (CheckPreorderUnlock) reads its key file from the
// title's installed game data. On the console it builds a file system media
// on that directory and overlays it at "/" on the I/O scheduler, so that
// "/Preorder/UnlockKey.txt.edat" resolves inside it, then removes the
// overlay again.
#pragma once

#include <cstdint>
#include <memory>

namespace ape::fios { class HostMedia; }

namespace sly {

// What every way of making extra content visible has in common: whether it is
// mounted (vtable 0x00B21A88). NOTE: class name assumed; ContentOverlay is the
// only derived class.
class ContentMount {
public:
    // @func 0x007887A8 ContentMount::~ContentMount
    // @func 0x007887B8 ContentMount::~ContentMount (deleting)
    virtual ~ContentMount() = default;
    // @func 0x007887FC ContentMount::Mount
    virtual void Mount(const char* /*directory*/) { mounted = true; }
    // @func 0x00788808 ContentMount::Unmount
    virtual void Unmount() { mounted = false; }

    bool mounted = false;   // +0x04
};

class ContentOverlay : public ContentMount {
public:
    ContentOverlay() = default;
    // @func 0x007889AC ContentOverlay::~ContentOverlay
    // @func 0x007889BC ContentOverlay::~ContentOverlay (deleting)
    ~ContentOverlay() override;
    // slot 2: overlays `directory` at "/". Errors are logged; the overlay
    // then simply is not there.
    void Mount(const char* directory) override;
    // slot 3: removes the overlay again.
    void Unmount() override;

    int32_t overlayId = -1;                           // +0x08 scheduler overlay, -1 without one
    std::unique_ptr<ape::fios::HostMedia> media;      // +0x0C
};

} // namespace sly

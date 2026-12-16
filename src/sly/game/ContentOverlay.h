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

class ContentOverlay {
public:
    ContentOverlay() = default;
    // @func 0x007889AC ContentOverlay::~ContentOverlay
    // @func 0x007889BC ContentOverlay::~ContentOverlay (deleting)
    virtual ~ContentOverlay();
    // slot 2: overlays `directory` at "/". Errors are logged; the overlay
    // then simply is not there.
    virtual void Mount(const char* directory);
    // slot 3: removes the overlay again.
    virtual void Unmount();

    bool mounted = false;                             // +0x04 Mount was called
    int32_t overlayId = -1;                           // +0x08 scheduler overlay, -1 without one
    std::unique_ptr<ape::fios::HostMedia> media;      // +0x0C
};

} // namespace sly

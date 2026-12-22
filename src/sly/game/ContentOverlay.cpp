// openTIT - Content directory overlay. See ContentOverlay.h.
#include "sly/game/ContentOverlay.h"

#include "ape/file/Fios.h"
#include "platform/Platform.h"
#include "sly/game/SystemMessages.h"

namespace sly {

ContentOverlay::~ContentOverlay() = default;

// @func 0x0049146C ContentOverlay::Mount
void ContentOverlay::Mount(const char* directory)
{
    ContentMount::Mount(directory);
    ape::fios::Scheduler* scheduler = ape::fios::Scheduler::GetDefault();
    if (!scheduler)
        return;
    media = std::make_unique<ape::fios::HostMedia>(directory);
    const uint32_t error = scheduler->AddOverlay("/", media.get(), "/", &overlayId);
    if (error != ape::fios::kError_None) {
        plat::Log(plat::LogLevel::Warning, "Content overlay of %s failed: %s\n", directory,
                  FiosErrorName(int32_t(error)));
        media.reset();
        overlayId = -1;
    }
}

// @func 0x004915A4 ContentOverlay::Unmount
void ContentOverlay::Unmount()
{
    if (overlayId != -1) {
        ape::fios::Scheduler* scheduler = ape::fios::Scheduler::GetDefault();
        const uint32_t error = scheduler ? scheduler->RemoveOverlay(overlayId) : uint32_t(ape::fios::kError_None);
        if (error != ape::fios::kError_None) {
            plat::Log(plat::LogLevel::Warning, "Content overlay removal failed: %s\n", FiosErrorName(int32_t(error)));
        } else {
            overlayId = -1;
            media.reset();
        }
    }
    ContentMount::Unmount();
}

} // namespace sly

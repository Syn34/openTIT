#include "middleware/navpower/NavMover.h"

#include "middleware/navpower/NavLocked.h"
#include "middleware/navpower/NavReplay.h"

namespace navpower {

// TODO(0x006AB3C8 Mover::~Mover)
// TODO(0x006B0538 Mover::~Mover)  (deleting destructor)
Mover::~Mover() {}

void Mover::operator delete(void* p) { r8::Memory().Free(p); }

// @func 0x006A2AC8 DestroyMover
void DestroyMover(Mover* mover) {
    api::NavLock lock;
    replay::LogDestroyMover(mover->replayId_140);
    delete mover;
}

// @func 0x006A6E90 QueryMoverMode
void QueryMoverMode(const Mover* mover, int32_t* out) {
    *out = 0;
    if (!mover) return;
    if (mover->mode_2F4 != kMoverModePuppet) {
        const auto* link = mover->linked_148.link_10;
        if (!link || !*link) return;
    }
    if (mover->createdOffGraph_14) return;
    constexpr uint64_t kFrozen = 1ull << 62, kTranslationFrozen = 1ull << 61;
    if (mover->flags_388 & (kFrozen | kTranslationFrozen)) return;
    if (mover->behaviour_30C) mover->behaviour_30C->QueryMode(out);
}

}  // namespace navpower

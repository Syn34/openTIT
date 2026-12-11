// Teardown of saved collision-agent records (see hkSerializedAgentNnEntry.h).
#include "middleware/havok/hkSerializedAgentNnEntry.h"
#include "middleware/havok/hkMemory.h"

namespace hk {

SerializedTrack1nInfo::~SerializedTrack1nInfo()
{
    MemoryAllocator& heap = MemoryRouter::getInstance().heap();
    if (sectors.ownsStorage()) {
        for (int i = 0; i < sectors.size(); ++i) {
            if (sectors[i])
                heap.blockFree(sectors[i], kSectorSize);
        }
    }
    if (subTracks.ownsStorage()) {
        for (int i = 0; i < subTracks.size(); ++i) {
            if (SubTrack* sub = subTracks[i]) {
                sub->~SubTrack();
                heap.blockFree(sub, kSubTrackSize);
            }
        }
    }
    subTracks.clearAndDeallocate();
    sectors.clearAndDeallocate();
}

// Releases both bodies, the saved track and the three arrays. Members are declared in
// the order the original releases them in reverse, so the implicit member
// destruction does the rest.
// @func 0x009DE948 hkpSerializedAgentNnEntry::~hkpSerializedAgentNnEntry
SerializedAgentNnEntry::~SerializedAgentNnEntry()
{
    // The console build drops the body references first.
    m_bodyA = nullptr;
    m_bodyB = nullptr;
}

// @func 0x009DE3F0 hkpSerializedAgentNnEntry::~hkpSerializedAgentNnEntry (deleting)
void SerializedAgentNnEntry::destroyAndFree(SerializedAgentNnEntry* entry)
{
    const int size = entry->m_memSizeAndFlags;
    entry->~SerializedAgentNnEntry();
    MemoryRouter::getInstance().heap().blockFree(entry, size);
}

} // namespace hk

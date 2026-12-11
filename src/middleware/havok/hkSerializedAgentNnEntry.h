// Saved collision-agent state (hkpSerializedAgentNnEntry and its 1-n agent tracks), as
// stored by hkpPhysicsSystemWithContacts. The port only needs to release what these
// records own when they are destroyed.
#pragma once
#include <cstdint>

#include "middleware/havok/hkArray.h"
#include "middleware/havok/hkReferencedObject.h"

namespace hk {

// hkpSerializedTrack1nInfo: a saved 1-n agent track. It owns its 512-byte agent
// sectors (hkpAgent1nSector, heap blocks) and its sub-tracks (hkpSerializedSubTrack1nInfo,
// 0x20-byte heap objects that are tracks themselves plus two offsets), each held by
// pointer. Arrays the track does not own (packfile data) are left alone.
struct SerializedTrack1nInfo {
    static constexpr int kSectorSize = 0x200;
    static constexpr int kSubTrackSize = 0x20;
    struct Sector { std::uint8_t bytes[kSectorSize]; };
    struct SubTrack;

    SerializedTrack1nInfo() = default;
    SerializedTrack1nInfo(const SerializedTrack1nInfo&) = delete;
    SerializedTrack1nInfo& operator=(const SerializedTrack1nInfo&) = delete;
    ~SerializedTrack1nInfo();

    Array<Sector*> sectors;
    Array<SubTrack*> subTracks;
};

struct SerializedTrack1nInfo::SubTrack {
    SerializedTrack1nInfo track;
    std::int32_t offsetOfSector = 0;
    std::int32_t offsetInSector = 0;
};

// hkpSerializedAgentNnEntry: one saved contact agent between two bodies.
class SerializedAgentNnEntry : public ReferencedObject {
public:
    // Contact point as saved (position + separating normal/distance).
    struct ContactPoint { float position[4]; float separatingNormal[4]; };

    ~SerializedAgentNnEntry() override;
    // Deleting destructor: tear down and return the object's bytes to the heap.
    static void destroyAndFree(SerializedAgentNnEntry* entry);

private:
    RefPtr<ReferencedObject> m_bodyA;
    RefPtr<ReferencedObject> m_bodyB;
    std::uint8_t m_agentTypeAndAtom[0x50 - 0x10];   // agent type, contact atom (plain data)
    Array<std::uint8_t> m_propertiesStream;
    Array<ContactPoint> m_contactPoints;
    Array<std::uint8_t> m_cpIdMgr;
    std::uint8_t m_nnEntryData[0xA0];
    SerializedTrack1nInfo m_trackInfo;
    std::uint8_t m_endianCheckBuffer[4];
    std::uint32_t m_version;
};

} // namespace hk

// hkp3AxisSweep: Havok's sort-and-sweep broad phase. Each object has a node with its
// quantised (16-bit) AABB; the node array is what the overlap test and the AABB cache
// size work from.
#pragma once
#include <cstdint>

#include "middleware/havok/hkArray.h"

namespace hk {

class ThreeAxisSweep {
public:
    // hkpBroadPhaseHandle: the node index of an object.
    struct Handle {
        std::uint32_t id;
    };

    // Whether the quantised AABBs of two objects overlap (touching counts).
    bool areAabbsOverlapping(const Handle& a, const Handle& b) const;
    // Bytes needed by an AABB cache over all live nodes.
    int getAabbCacheSize() const;

private:
    // hkpBpNode (16 bytes): y/z bounds, then x bounds, then the object.
    struct Node {
        std::uint16_t minY, minZ, maxY, maxZ;
        std::uint16_t minX, maxX;
        std::uint32_t handle;
    };
    static constexpr int kCacheHeaderSize = 0x24;
    static constexpr int kCacheBytesPerNode = 0x18;

    Array<Node> m_nodes;        // +0xA0
    std::uint8_t pad[0x24];
    int m_numMarkers = 0;       // +0xD0 marker nodes, not real objects (NOTE: role inferred)
};

} // namespace hk

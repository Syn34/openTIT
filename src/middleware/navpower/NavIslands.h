// NavPower connectivity groups ("islands"): every area carries the id of the island it belongs
// to (bits 7..24 of Area::flags_28, 0x3FFFF = not assigned). An island records which other
// islands it touches; ids of dissolved islands are recycled.
#pragma once

#include <cstdint>
#include <list>
#include <vector>

#include "middleware/navpower/NavArea.h"
#include "middleware/navpower/NavSpatial.h"

namespace navpower::islands {

constexpr uint32_t kNoIsland = 0x3FFFF;
inline uint32_t IslandOf(const area::Area& a) { return (a.flags_28 >> 7) & kNoIsland; }
inline void SetIsland(area::Area& a, uint32_t id) { a.flags_28 = (a.flags_28 & ~0x01FFFF80u) | ((id & kNoIsland) << 7); }

struct Island;

// Connection from one island to another (each side keeps one).
struct IslandLink {
    Island* other;
    uint8_t flag;   // NOTE: meaning unknown
    int32_t value;  // NOTE: meaning unknown
};

// NOTE: object referenced from IslandMap::owner_14; only its word at +0x28 is read.
struct IslandOwner {
    uint8_t pad_0[0x28];
    uint32_t field_28;
};

struct Island {  // 0x28 bytes in the original
    const IslandOwner* owner_0;
    uint32_t ownerField_4;  // copy of owner_0->field_28
    uint32_t id_8;
    uint8_t flag_C;
    uint32_t field_10;      // 0xFFFF when reset
    uint32_t field_14;
    std::vector<IslandLink> links_18;

    void Reset() { flag_C = 0; field_10 = 0xFFFF; field_14 = 0; }
};

struct IslandMap {
    int32_t liveCount_0 = 0;          // islands in use
    std::list<uint32_t> freeIds_4;    // recycled ids (PS3: pooled list nodes at +4/+8)
    const IslandOwner* owner_14 = nullptr;
    std::vector<Island*> islands_18;  // indexed by island id (null until first used)

    // Dissolves the island `area` belongs to: recycles its id, unlinks it from every island
    // it touches and marks all areas reachable from `area` through edges within the island as
    // unassigned. Those areas are appended to `removed` when given.
    void RemoveIsland(area::Area& area, std::vector<area::Area*>* removed);
    // RemoveIsland for every listed area that still belongs to an island.
    void RemoveIslands(const spatial::PodArray<area::Area*>& areas);
    // RemoveIsland for every static and dynamic area of `graph` (sub-areas instead of owners
    // that have them).
    void RemoveGraphIslands(const area::Graph& graph);

private:
    Island* IslandFor(uint32_t id);  // creates the record on first use
};

}  // namespace navpower::islands

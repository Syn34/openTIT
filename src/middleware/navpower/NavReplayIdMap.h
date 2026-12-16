// Replay id -> live object map used by the replay players (one per object kind).
#pragma once

#include <cstdint>

namespace navpower::replay {

// Linear array of (replay id, object) pairs; storage comes from the NavPower heap in
// `category`.
struct ReplayIdMap {
    struct Entry {
        uint32_t replayId;
        void* object;
    };
    Entry* data = nullptr;
    int32_t count = 0;
    int32_t capacity = 0;
    uint32_t category = 0;
    void* Find(uint32_t replayId) const;  // null when the id is unknown
    // Maps `replayId` to `object` (replacing an existing entry, else appending).
    void Set(uint32_t replayId, void* object);
    // Drops the entry of `replayId` (keeping the order of the others).
    void Remove(uint32_t replayId);
    void Clear();  // empties the map and frees the storage
};

}  // namespace navpower::replay

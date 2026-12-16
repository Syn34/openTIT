// The replay player's id -> object table: every object a recorded session created (obstacles,
// links, navigators, paths ...) is recorded with an id; while a recording plays back, the
// player keeps the live handle created for each id so later commands can find it.
#pragma once

#include <cstdint>
#include <vector>

#include "middleware/navpower/NavRefs.h"
#include "middleware/navpower/NavSmall3.h"

namespace navpower::r23 { struct ShutdownCallbacks; }
namespace navpower::replay { class ReplaySource; }

namespace navpower::replay {

class ObjectMap {
public:
    ObjectMap() = default;
    ObjectMap(const ObjectMap&) = delete;
    ObjectMap& operator=(const ObjectMap&) = delete;
    ~ObjectMap() { Clear(); }

    // Appends a new (id, handle) entry, taking a reference to the handle's block.
    void PushBack(uint32_t id, const refs::RefPtr& handle);
    // Points the entry for `id` at `handle`, appending one when the id is new.
    void Set(uint32_t id, const refs::RefPtr& handle);
    // Removes `id`'s entry (dropping its reference); later entries move up. No-op when absent.
    void Erase(uint32_t id);
    // The handle recorded for `id`, or null.
    const refs::RefPtr* Find(uint32_t id) const;
    // The object behind `id`'s handle, or null.
    refs::RefTarget* Object(uint32_t id) const;
    void Clear();
    // The object of the i-th entry (null when its handle is empty or detached).
    refs::RefTarget* ObjectAt(size_t i) const {
        const refs::RefBlock* b = entries_[i].handle.block;
        return b ? b->object_0 : nullptr;
    }
    size_t Size() const { return entries_.size(); }

private:
    struct Entry {
        uint32_t id;
        refs::RefPtr handle;  // owns one reference
    };
    std::vector<Entry> entries_;
};

// Typed view of a recorded object (the handle block's object is the NavPower object itself).
template <typename T>
T* ObjectAs(const ObjectMap& map, uint32_t id) {
    return reinterpret_cast<T*>(map.Object(id));
}

// Player of planner records (replay category 1, vtable 0x00F2C228): keeps the objects the
// replayed calls created, by recorded id.
class Player : public small3::VirtualObject {
public:
    // Slots 0/1 of the original vtable: complete / deleting destructor.
    void Slot0() override { Clear(); }
    void Slot1() override;
    void Slot2() override {}

    // Destroys every replayed obstacle and forgets all recorded objects (replay stopped).
    void DestroyAll();
    void Clear();

    ObjectMap obstacles_4;
    ObjectMap links_14;
    ObjectMap paths_24;
};

// Creates the planner replay player and registers its decoder with `callbacks`.
Player* CreatePlannerReplayPlayer(r23::ShutdownCallbacks* callbacks);
// Replays one planner record (DecodeFn). False for an unknown type or a failed call.
bool DecodePlannerRecord(uint16_t type, uint32_t data, ReplaySource* source, void* out);

}  // namespace navpower::replay

// hkMap / hkPointerMap compat: open-addressing hash map with linear probing over a
// power-of-two table. Empty slots hold the all-ones key. The element-count word keeps
// hkArray's "storage not owned" flag in its top bit (set when the table lives in
// caller-provided memory).
#pragma once
#include <cstdint>

#include "middleware/havok/hkMemory.h"

namespace hk {

template <typename Key>
class HashMap {
public:
    struct Pair {
        Key key;
        Key value;
    };
    static constexpr Key kEmptyKey = Key(~Key(0));
    static constexpr std::int32_t kDontDeallocateFlag = std::int32_t(0x80000000u);

    // Table size in bytes for a map expected to hold numKeys keys: twice the key count
    // rounded up to a power of two, at least 8 slots.
    static int sizeInBytesFor(int numKeys);

    // Uses caller memory as the (empty) table.
    void init(void* memory, int sizeInBytes);
    // Removes every key; keeps the table and its ownership flag.
    void clear();

    // Frees an owned table back to `alloc` and leaves the map empty with no table.
    void clearAndDeallocate(MemoryAllocator& alloc);
    // Grows the table so numElements keys fit at the target load factor.
    bool reserve(MemoryAllocator& alloc, int numElements);
    // Rehashes every key into a new table of newCapacity slots (at least 8).
    // Fails, leaving the map untouched, if the allocation fails.
    bool resizeTable(MemoryAllocator& alloc, int newCapacity);

    // Sets key -> value. Returns true if the key was not present before.
    bool insert(MemoryAllocator& alloc, Key key, Key value);
    // Adds key -> value for a key known to be absent (no search for an existing pair).
    void insertNew(MemoryAllocator& alloc, Key key, Key value);
    // Slot of `key`, inserting it with `value` first if absent (an existing value is kept).
    int findOrInsertKey(MemoryAllocator& alloc, Key key, Key value);
    // Removes the pair in slot `index`, shifting later colliding keys back so every
    // remaining key stays reachable from its home slot.
    void remove(int index);
    // Returns false if the key was not present.
    bool remove(Key key);

    Key getWithDefault(Key key, Key defaultValue) const;
    // Slot index of `key`, or capacity() (the end iterator) if absent.
    int findKey(Key key) const;

    int capacity() const { return m_hashMod + 1; }
    // The slot table (capacity() entries; free slots hold kEmptyKey), for iteration.
    const Pair* slots() const { return m_elem; }
    int size() const { return m_numElems & ~kDontDeallocateFlag; }

private:
    bool needsGrow() const { return size() * 2 > m_hashMod; }
    std::uint32_t hashSlot(Key key) const
    {
        return (std::uint32_t(key >> 4) * 0x9E3779B1u) & std::uint32_t(m_hashMod);
    }

    Pair* m_elem = nullptr;
    std::int32_t m_numElems = 0;
    std::int32_t m_hashMod = -1;
};

using PointerMap64 = HashMap<std::uint64_t>;
using PointerMap32 = HashMap<std::uint32_t>;

} // namespace hk

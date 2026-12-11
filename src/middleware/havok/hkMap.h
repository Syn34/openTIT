// hkMap / hkPointerMap compat: open-addressing hash map with linear probing over a
// power-of-two table. Empty slots hold the all-ones key. The element-count word keeps
// hkArray's "storage not owned" flag in its top bit (set when the table lives in
// caller-provided memory).
#pragma once
#include <cstdint>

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

    Key getWithDefault(Key key, Key defaultValue) const;
    // Slot index of `key`, or capacity() (the end iterator) if absent.
    int findKey(Key key) const;

    int capacity() const { return m_hashMod + 1; }
    int size() const { return m_numElems & ~kDontDeallocateFlag; }

private:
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

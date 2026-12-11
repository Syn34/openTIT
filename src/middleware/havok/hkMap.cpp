// hkMap / hkPointerMap compat (see hkMap.h).
#include "middleware/havok/hkMap.h"

namespace hk {

// @func 0x007CD138 hkMapBase::getSizeInBytesFor
template <typename Key>
int HashMap<Key>::sizeInBytesFor(int numKeys)
{
    const int wanted = numKeys * 2;
    int slots = 8;
    while (slots < wanted)
        slots *= 2;
    // NOTE: the original assumes 16-byte pairs (64-bit keys) here for every map.
    return slots * 16;
}

// @func 0x007CD390 hkMap<hkUint64,hkUint64>::init(void* memory, int sizeInBytes)
template <typename Key>
void HashMap<Key>::init(void* memory, int sizeInBytes)
{
    m_elem = static_cast<Pair*>(memory);
    m_numElems = kDontDeallocateFlag;
    m_hashMod = int(unsigned(sizeInBytes) / sizeof(Pair)) - 1;
    for (int i = 0; i <= m_hashMod; ++i)
        m_elem[i].key = kEmptyKey;
}

// @func 0x007CD408 hkMap<hkUint64,hkUint64>::clear
template <typename Key>
void HashMap<Key>::clear()
{
    for (int i = 0; i <= m_hashMod; ++i)
        m_elem[i].key = kEmptyKey;
    m_numElems &= kDontDeallocateFlag;
}

// @func 0x007CD168 hkMap<hkUint64,hkUint64>::getWithDefault
// (the 32-bit instantiation is UintMap::getWithDefault, hkString.cpp)
template <typename Key>
Key HashMap<Key>::getWithDefault(Key key, Key defaultValue) const
{
    const int found = findKey(key);
    return found < capacity() ? m_elem[found].value : defaultValue;
}

// @func 0x007CD1EC hkMap<hkUint64,hkUint64>::findKey
// @func 0x007CD304 hkMap<hkUint32,hkUint32>::findKey
template <typename Key>
int HashMap<Key>::findKey(Key key) const
{
    if (m_hashMod > 0) {
        std::uint32_t slot = hashSlot(key);
        while (m_elem[slot].key != kEmptyKey) {
            if (m_elem[slot].key == key)
                return int(slot);
            slot = (slot + 1) & std::uint32_t(m_hashMod);
        }
    }
    return capacity();
}

template class HashMap<std::uint64_t>;
template class HashMap<std::uint32_t>;

} // namespace hk

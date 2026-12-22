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
// @func 0x007CDAC8 hkMap<hkUint32,hkUint32>::init(void* memory, int sizeInBytes)
// @func 0x007CDB18 hkPointerMap<hkUint32>::init (forwards to the hkMap<hkUint32> copy)
// @func 0x007CD3E0 hkPointerMap<hkUint64>::init (forwards to the hkMap<hkUint64> copy)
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
// @func 0x007CDB40 hkMap<hkUint32,hkUint32>::clear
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

// @func 0x007CDB90 hkMap<hkUint32,hkUint32>::clearAndDeallocate
// @func 0x007CD458 hkMap<hkUint64,hkUint64>::clearAndDeallocate
template <typename Key>
void HashMap<Key>::clearAndDeallocate(MemoryAllocator& alloc)
{
    clear();
    if (m_numElems >= 0) // table is owned
        alloc.blockFree(m_elem, capacity() * int(sizeof(Pair)));
    m_elem = nullptr;
    m_numElems = 0;
    m_hashMod = -1;
}

// @func 0x007CD668 hkMap<hkUint32,hkUint32>::resizeTable
// @func 0x007CDE08 hkMap<hkUint64,hkUint64>::resizeTable
// @func 0x00825C30 hkMap<hkDataObject::Handle,int>::resizeTable (hkDataObjectToNative's maps,
// @func 0x00826360 hkMap<hkDataObject::Handle,ObjectInfo>::resizeTable   keyed by object in the port)
// @func 0x00A7B3B0 hkMap<int,int>::resizeTable (copy on the NavPower side's allocator; it
// does not enforce the 8-slot minimum, which its only caller never goes below)
template <typename Key>
bool HashMap<Key>::resizeTable(MemoryAllocator& alloc, int newCapacity)
{
    if (newCapacity < 8)
        newCapacity = 8;
    auto* fresh = static_cast<Pair*>(alloc.blockAlloc(newCapacity * int(sizeof(Pair))));
    if (!fresh)
        return false;

    Pair* const oldElem = m_elem;
    const int oldCapacity = capacity();
    const bool ownedOld = m_numElems >= 0;

    m_elem = fresh;
    for (int i = 0; i < newCapacity; ++i)
        m_elem[i].key = kEmptyKey;
    m_hashMod = newCapacity - 1;
    m_numElems = 0;

    for (int i = 0; i < oldCapacity; ++i) {
        if (oldElem[i].key != kEmptyKey)
            insert(alloc, oldElem[i].key, oldElem[i].value);
    }
    if (ownedOld)
        alloc.blockFree(oldElem, oldCapacity * int(sizeof(Pair)));
    return true;
}

// @func 0x007CD848 hkMap<hkUint32,hkUint32>::reserve
template <typename Key>
bool HashMap<Key>::reserve(MemoryAllocator& alloc, int numElements)
{
    const int wanted = numElements * 2;
    int slots = 8;
    while (slots < wanted)
        slots *= 2;
    return resizeTable(alloc, slots);
}

// @func 0x007CD9B4 hkMap<hkUint32,hkUint32>::insert
// @func 0x007CDFE8 hkMap<hkUint64,hkUint64>::insert
template <typename Key>
bool HashMap<Key>::insert(MemoryAllocator& alloc, Key key, Key value)
{
    if (needsGrow())
        resizeTable(alloc, capacity() * 2);
    std::uint32_t slot = hashSlot(key);
    bool isNew = true;
    while (m_elem[slot].key != kEmptyKey) {
        if (m_elem[slot].key == key) {
            isNew = false;
            break;
        }
        slot = (slot + 1) & std::uint32_t(m_hashMod);
    }
    if (isNew)
        ++m_numElems;
    m_elem[slot].key = key;
    m_elem[slot].value = value;
    return isNew;
}

// @func 0x00A7B578 hkMap<int,int>::insertNew
template <typename Key>
void HashMap<Key>::insertNew(MemoryAllocator& alloc, Key key, Key value)
{
    if (needsGrow())
        resizeTable(alloc, capacity() * 2);
    std::uint32_t slot = hashSlot(key);
    while (m_elem[slot].key != kEmptyKey)
        slot = (slot + 1) & std::uint32_t(m_hashMod);
    ++m_numElems;
    m_elem[slot].key = key;
    m_elem[slot].value = value;
}

// @func 0x007CD898 hkMap<hkUint32,hkUint32>::findOrInsertKey
template <typename Key>
int HashMap<Key>::findOrInsertKey(MemoryAllocator& alloc, Key key, Key value)
{
    if (needsGrow())
        resizeTable(alloc, capacity() * 2);
    std::uint32_t slot = hashSlot(key);
    while (m_elem[slot].key != key) {
        if (m_elem[slot].key == kEmptyKey) {
            m_elem[slot].key = key;
            m_elem[slot].value = value;
            ++m_numElems;
            break;
        }
        slot = (slot + 1) & std::uint32_t(m_hashMod);
    }
    return int(slot);
}

// @func 0x007CDC30 hkMap<hkUint32,hkUint32>::remove(Iterator)
// @func 0x007CD4F8 hkMap<hkUint64,hkUint64>::remove(Iterator)
template <typename Key>
void HashMap<Key>::remove(int index)
{
    const std::uint32_t mask = std::uint32_t(m_hashMod);
    --m_numElems;
    m_elem[index].key = kEmptyKey;

    std::uint32_t hole = std::uint32_t(index);
    for (std::uint32_t j = (hole + 1) & mask; m_elem[j].key != kEmptyKey; j = (j + 1) & mask) {
        const std::uint32_t home = hashSlot(m_elem[j].key);
        // The key at j may move into the hole unless its home slot lies cyclically in
        // (hole, j], in which case the hole does not break its probe chain.
        const bool homeBetween = hole <= j ? (home > hole && home <= j) : (home > hole || home <= j);
        if (homeBetween)
            continue;
        m_elem[hole] = m_elem[j];
        m_elem[j].key = kEmptyKey;
        hole = j;
    }
}

// @func 0x007CDDA8 hkMap<hkUint32,hkUint32>::remove(key)
template <typename Key>
bool HashMap<Key>::remove(Key key)
{
    const int found = findKey(key);
    if (found > m_hashMod)
        return false;
    remove(found);
    return true;
}

// The maps' destructors. The owners release the slot storage with clearAndDeallocate()
// first, so the destructor itself has nothing left to do.
// @func 0x007CD128 hkMap<hkUint32,hkUint32>::~hkMap
// @func 0x007CD130 hkMap<hkUint64,hkUint64>::~hkMap
template <typename Key>
void destroyReleasedMap(HashMap<Key>& /*map*/)
{
}
template void destroyReleasedMap<std::uint32_t>(HashMap<std::uint32_t>&);
template void destroyReleasedMap<std::uint64_t>(HashMap<std::uint64_t>&);

template class HashMap<std::uint64_t>;
template class HashMap<std::uint32_t>;

} // namespace hk

// hkCachedHashMap<hkStringMapOperations> (see hkCachedHashMap.h).
#include "middleware/havok/hkCachedHashMap.h"

#include "middleware/havok/hkMemory.h"
#include "middleware/havok/hkString.h"

namespace hk {

namespace {
MemoryAllocator& tableAllocator() { return ContainerHeapAllocator::s_alloc; }
} // namespace

// @func 0x007F0308 hkCachedHashMap<hkStringMapOperations>::hkCachedHashMap
CachedStringMap::CachedStringMap()
{
    const int bytes = int(sizeof(Entry)) * kInitialCapacity;
    m_elem = static_cast<Entry*>(tableAllocator().blockAlloc(bytes));
    for (int i = 0; i < kInitialCapacity; ++i)
        m_elem[i].hash = kEmpty;
    m_numElems = 0;
    m_hashMod = kInitialCapacity - 1;
}

// @func 0x007EFEE8 hkCachedHashMap<hkStringMapOperations>::~hkCachedHashMap
CachedStringMap::~CachedStringMap()
{
    tableAllocator().blockFree(m_elem, int(sizeof(Entry)) * (m_hashMod + 1));
}

std::uint32_t CachedStringMap::hash(const char* key)
{
    std::uint32_t h = 0;
    for (; *key; ++key)
        h = h * 31 + std::uint32_t(static_cast<signed char>(*key));
    return h & 0x7FFFFFFFu;
}

// Doubles the table and re-inserts every entry.
// @func 0x007EFF50 hkCachedHashMap<hkStringMapOperations>::resizeTable
void CachedStringMap::resizeTable(int newCapacity)
{
    Entry* oldElem = m_elem;
    const int oldCapacity = m_hashMod + 1;
    m_elem = static_cast<Entry*>(tableAllocator().blockAlloc(int(sizeof(Entry)) * newCapacity));
    for (int i = 0; i < newCapacity; ++i)
        m_elem[i].hash = kEmpty;
    m_numElems = 0;
    m_hashMod = newCapacity - 1;
    for (int i = 0; i < oldCapacity; ++i)
        if (oldElem[i].hash != kEmpty)
            insert(oldElem[i].key, oldElem[i].value);
    tableAllocator().blockFree(oldElem, int(sizeof(Entry)) * oldCapacity);
}

// The table grows once it would be more than half full.
// @func 0x007F00B0 hkCachedHashMap<hkStringMapOperations>::insert
void CachedStringMap::insert(const char* key, Value value)
{
    const std::uint32_t h = hash(key);
    if (2 * m_numElems > m_hashMod)
        resizeTable(2 * (m_hashMod + 1));
    std::uint32_t i = h & std::uint32_t(m_hashMod);
    for (;; i = (i + 1) & std::uint32_t(m_hashMod)) {
        Entry& e = m_elem[i];
        if (e.hash == kEmpty) {
            ++m_numElems;
            break;
        }
        if (e.hash == h && String::strCmp(key, e.key) == 0)
            break;
    }
    m_elem[i] = {h, key, value};
}

// @func 0x007EFC50 hkCachedHashMap<hkStringMapOperations>::findKey
CachedStringMap::Iterator CachedStringMap::findKey(const char* key) const
{
    const std::uint32_t h = hash(key);
    for (std::uint32_t i = h & std::uint32_t(m_hashMod);; i = (i + 1) & std::uint32_t(m_hashMod)) {
        const Entry& e = m_elem[i];
        if (e.hash == kEmpty)
            return m_hashMod + 1;
        if (e.hash == h && String::strCmp(key, e.key) == 0)
            return Iterator(i);
    }
}

// @func 0x007F0240 hkCachedHashMap<hkStringMapOperations>::getOrInsert
CachedStringMap::Value CachedStringMap::getOrInsert(const char* key, Value defaultValue)
{
    const Iterator it = findKey(key);
    if (isValid(it))
        return getValue(it);
    insert(key, defaultValue);
    return defaultValue;
}

// @func 0x007EFE30 hkCachedHashMap<hkStringMapOperations>::get
Result CachedStringMap::get(const char* key, Value* valueOut) const
{
    const Iterator it = findKey(key);
    if (!isValid(it))
        return kFailure;
    *valueOut = getValue(it);
    return kSuccess;
}

// @func 0x007EFEB8 hkCachedHashMap<hkStringMapOperations>::getWithDefault
CachedStringMap::Value CachedStringMap::getWithDefault(const char* key, Value defaultValue) const
{
    Value value = defaultValue;
    get(key, &value);
    return value;
}

// @func 0x007EFDB8 hkCachedHashMap<hkStringMapOperations>::remove(key)
Result CachedStringMap::remove(const char* key)
{
    const Iterator it = findKey(key);
    if (!isValid(it))
        return kFailure;
    remove(it);
    return kSuccess;
}

// Frees the slot, then moves later entries of the same probe run back so lookups that
// pass through the freed slot still find them.
// @func 0x007EFA58 hkCachedHashMap<hkStringMapOperations>::remove(Iterator)
void CachedStringMap::remove(Iterator it)
{
    const std::uint32_t mask = std::uint32_t(m_hashMod);
    std::uint32_t hole = std::uint32_t(it);
    m_elem[hole].hash = kEmpty;
    --m_numElems;
    for (std::uint32_t j = (hole + 1) & mask; m_elem[j].hash != kEmpty; j = (j + 1) & mask) {
        const std::uint32_t home = m_elem[j].hash & mask;
        // Entry j may fill the hole unless its home slot lies cyclically in (hole, j].
        const bool homeBetween = hole <= j ? (home > hole && home <= j) : (home > hole || home <= j);
        if (!homeBetween) {
            m_elem[hole] = m_elem[j];
            m_elem[j].hash = kEmpty;
            hole = j;
        }
    }
}

// @func 0x007EFC00 hkCachedHashMap<hkStringMapOperations>::clear
void CachedStringMap::clear()
{
    for (int i = 0; i <= m_hashMod; ++i)
        m_elem[i].hash = kEmpty;
    m_numElems = 0;
}

// @func 0x007EF900 hkCachedHashMap<hkStringMapOperations>::getIterator
CachedStringMap::Iterator CachedStringMap::getIterator() const
{
    if (m_hashMod < 0)
        return 0;
    Iterator i = 0;
    while (i <= m_hashMod && m_elem[i].hash == kEmpty)
        ++i;
    return i;
}

// @func 0x007EF9C0 hkCachedHashMap<hkStringMapOperations>::getNext
CachedStringMap::Iterator CachedStringMap::getNext(Iterator it) const
{
    Iterator i = it + 1;
    while (i <= m_hashMod && m_elem[i].hash == kEmpty)
        ++i;
    return i;
}

} // namespace hk

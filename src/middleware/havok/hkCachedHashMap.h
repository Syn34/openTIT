// hkCachedHashMap<hkStringMapOperations>: an open-addressing string -> word map that
// stores each key's hash next to it (hkStorageStringMap and hkStringMap build on it).
// Keys are not copied; the caller keeps them alive. Iterators are slot indices.
#pragma once
#include <cstdint>

#include "middleware/havok/hkMemorySystem.h"   // hk::Result

namespace hk {

class CachedStringMap {
public:
    using Iterator = int;
    using Value = std::uintptr_t;

    CachedStringMap();
    ~CachedStringMap();
    CachedStringMap(const CachedStringMap&) = delete;
    CachedStringMap& operator=(const CachedStringMap&) = delete;

    // hkStringMapOperations::hash: h = h * 31 + c, top bit cleared.
    static std::uint32_t hash(const char* key);

    // Sets the value of `key`, adding it when new.
    void insert(const char* key, Value value);
    // The slot of `key`, or an invalid iterator.
    Iterator findKey(const char* key) const;
    // The value of `key`; a missing key is added with `defaultValue`.
    Value getOrInsert(const char* key, Value defaultValue);
    Result get(const char* key, Value* valueOut) const;
    Value getWithDefault(const char* key, Value defaultValue) const;
    Result remove(const char* key);
    void remove(Iterator it);
    void clear();
    int getSize() const { return m_numElems; }

    Iterator getIterator() const;
    Iterator getNext(Iterator it) const;
    // @func 0x007EFA34 hkCachedHashMap<hkStringMapOperations>::isValid
    bool isValid(Iterator it) const { return it <= m_hashMod; }
    // @func 0x007EF960 hkCachedHashMap<hkStringMapOperations>::getKey
    const char* getKey(Iterator it) const { return m_elem[it].key; }
    // @func 0x007EF980 hkCachedHashMap<hkStringMapOperations>::getValue
    Value getValue(Iterator it) const { return m_elem[it].value; }
    // @func 0x007EF9A0 hkCachedHashMap<hkStringMapOperations>::setValue
    void setValue(Iterator it, Value value) { m_elem[it].value = value; }

private:
    struct Entry {
        std::uint32_t hash;   // kEmpty for a free slot
        const char* key;
        Value value;
    };
    static constexpr std::uint32_t kEmpty = 0xFFFFFFFFu;
    static constexpr int kInitialCapacity = 16;

    void resizeTable(int newCapacity);

    Entry* m_elem = nullptr;
    int m_numElems = 0;
    int m_hashMod = -1;   // capacity - 1 (a power of two minus one)
};

} // namespace hk

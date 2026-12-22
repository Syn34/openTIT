// Minimal hkArray-compatible container for the Havok compat layer.
// Layout matches hkArray: data pointer, size, capacity-and-flags. The top bit of the
// capacity word (DONT_DEALLOCATE_FLAG) marks storage the array does not own (e.g. data
// that lives inside a loaded packfile).
#pragma once
#include <cstdint>
#include <new>

#include "middleware/havok/hkMemory.h"

namespace hk {

class ArrayBase {
public:
    static constexpr int32_t kDontDeallocateFlag = int32_t(0x80000000u);
    static constexpr int32_t kCapacityMask = 0x3FFFFFFF;

    int size() const { return m_size; }
    int capacity() const { return m_capacityAndFlags & kCapacityMask; }
    bool ownsStorage() const { return m_capacityAndFlags >= 0; }

    // Frees owned storage through the container heap allocator and leaves the array
    // empty, with no storage and marked as not owning any.
    void clearAndDeallocate(int elemSize);
    // hkArray::removeAtAndCopy: drops element `index`, moving the later ones down so the
    // order is kept.
    void removeAtAndCopy(int index, int elemSize);

    // hkArrayUtil::_reserveMore: grow the storage to twice the current size (at least one
    // element). Storage the array does not own is copied into a fresh owned buffer.
    void reserveMore(MemoryAllocator& alloc, int elemSize);
    // hkArrayUtil::_reserve: make room for numElements; fails if the allocator is out of memory.
    bool reserve(MemoryAllocator& alloc, int numElements, int elemSize);
    // hkArrayUtil::_reduce: shrink owned storage to requestedCapacity, or move the elements
    // into the owner's in-place buffer (hkInplaceArray) when one is given and fits.
    void reduce(MemoryAllocator& alloc, int elemSize, void* inplaceMem, int requestedCapacity);

protected:
    void* m_data = nullptr;
    int32_t m_size = 0;
    int32_t m_capacityAndFlags = kDontDeallocateFlag;
};

template <typename T>
class Array : public ArrayBase {
public:
    Array() = default;
    Array(const Array&) = delete;
    Array& operator=(const Array&) = delete;
    ~Array() { clearAndDeallocate(); }

    T* begin() { return static_cast<T*>(m_data); }
    T* end() { return begin() + m_size; }
    T& operator[](int i) { return begin()[i]; }
    const T& operator[](int i) const { return static_cast<const T*>(m_data)[i]; }

    // hkArray::pushBack: appends a copy of `value`, growing the storage through the
    // container heap allocator when it is full.
    void pushBack(const T& value)
    {
        if (m_size == capacity())
            reserveMore(ContainerHeapAllocator::s_alloc, int(sizeof(T)));
        new (begin() + m_size) T(value);
        ++m_size;
    }

    // hkArray::setDataUserFree: an empty array uses these elements from now on, which stay the caller's.
    void setDataUserFree(T* elements, int numElements)
    {
        clearAndDeallocate();
        m_data = elements;
        m_size = numElements;
        m_capacityAndFlags = numElements | kDontDeallocateFlag;
    }

    // hkArray::clear: destroys the elements and keeps the storage.
    void clear()
    {
        for (int i = 0; i < m_size; ++i)
            begin()[i].~T();
        m_size = 0;
    }

    void clearAndDeallocate()
    {
        for (int i = 0; i < m_size; ++i)
            begin()[i].~T();
        ArrayBase::clearAndDeallocate(int(sizeof(T)));
    }
};

} // namespace hk

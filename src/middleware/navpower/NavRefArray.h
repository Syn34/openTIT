// Growable array of records that hold counted or weak references. Growing gives every record
// a new home: the references are taken there first and then dropped at the old place, so the
// objects never lose their last holder on the way.
#pragma once

#include <cstdint>
#include <new>

#include "middleware/navpower/NavMemory.h"
#include "middleware/navpower/NavRound8.h"

namespace navpower {

// T needs `void MoveTo(T& empty)` (take the references over, then let go of this record's)
// and `void ReleaseReferences()`.
template <typename T>
class RefArray {
public:
    explicit RefArray(uint32_t category = 0) : m_category(category) {}
    ~RefArray() {
        Resize(0);
        if (m_data) r8::Memory().Free(m_data);
    }
    RefArray(const RefArray&) = delete;
    RefArray& operator=(const RefArray&) = delete;

    int32_t Count() const { return m_count; }
    T* data() { return m_data; }
    const T* data() const { return m_data; }
    T* begin() { return m_data; }
    T* end() { return m_data + m_count; }
    T& operator[](int32_t i) { return m_data[i]; }

    // Records past `count` let go of their references; new ones start empty.
    void Resize(int32_t count) {
        if (count < 0) count = 0;
        while (m_count > count) m_data[--m_count].ReleaseReferences();
        if (count > m_capacity) Relocate(count);
        for (; m_count < count; ++m_count) new (&m_data[m_count]) T();
    }

    // Moves the records into a new block with room for `capacity` of them.
    void Relocate(int32_t capacity);

private:
    T* m_data = nullptr;
    int32_t m_count = 0;
    int32_t m_capacity = 0;
    uint32_t m_category;
};

// Instances of the original:
// @func 0x00A6FF30 RefArray<PlaybackGoal>::Relocate
// @func 0x00A79500 RefArray<WorldCorner>::Relocate
template <typename T>
void RefArray<T>::Relocate(int32_t capacity) {
    auto* moved = static_cast<T*>(
        r8::Memory().AllocateAligned(alignof(T), uint32_t(capacity) * uint32_t(sizeof(T)), m_category));
    for (int32_t i = 0; i < m_count; ++i) m_data[i].MoveTo(*new (&moved[i]) T());
    if (m_data) r8::Memory().Free(m_data);
    m_data = moved;
    m_capacity = capacity;
}

}  // namespace navpower

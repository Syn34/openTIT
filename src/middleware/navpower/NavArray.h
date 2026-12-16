// NavPower growable array of 4-byte elements (pointers, ids) on the NavPower heap.
#pragma once

#include <cstdint>

#include "middleware/navpower/NavMemory.h"
#include "middleware/navpower/NavRound8.h"

namespace navpower {

template <typename T>
struct HeapArray {
    // The original instances all store 4-byte elements (pointers on the PS3, ids).
    static_assert(sizeof(T) <= sizeof(void*), "pointer-sized elements only");

    T* data = nullptr;
    int32_t count = 0;
    int32_t capacity = 0;
    uint32_t category = 0;  // allocation category passed to the memory manager

    // Appends `value`, growing the storage to 1 element first and doubling after that.
    // @func 0x00A6AF20 HeapArray::PushBack
    // @func 0x00A6B0F8 HeapArray::PushBack
    // @func 0x00A6D588 HeapArray::PushBack
    // @func 0x00A73570 HeapArray::PushBack
    // @func 0x00A73B58 HeapArray::PushBack
    // @func 0x00A73D30 HeapArray::PushBack
    // @func 0x00A751B0 HeapArray::PushBack
    // @func 0x00A75388 HeapArray::PushBack
    void PushBack(const T& value) {
        if (count == capacity) {
            const T copy = value;  // `value` may live in the old storage
            Grow(capacity == 0 ? 1 : capacity * 2);
            data[count++] = copy;
            return;
        }
        data[count++] = value;
    }

    // Makes room for `n` elements (no-op when the capacity already suffices).
    void Reserve(int32_t n) {
        if (n > capacity) Grow(n);
    }

private:
    void Grow(int32_t newCapacity) {
        auto* grown = static_cast<T*>(
            r8::Memory().Allocate(static_cast<uint32_t>(newCapacity) * sizeof(T), category));
        for (int32_t i = 0; i < count; ++i) grown[i] = data[i];
        r8::Memory().Free(data);
        data = grown;
        capacity = newCapacity;
    }
};

}  // namespace navpower

namespace navpower::spatial {

// Growable array of plain records; storage grows to one element first, then doubles.
template <typename T>
struct PodArray {
    T* data = nullptr;
    int32_t count = 0;
    int32_t capacity = 0;
    uint32_t category = 0;

    void Reserve(int32_t n);
    void PushBack(const T& value);
    void Release();  // frees the storage (count/capacity reset)
};

}  // namespace navpower::spatial

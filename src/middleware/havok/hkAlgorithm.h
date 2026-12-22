// hkAlgorithm: Havok's in-place quicksort, and the element types the collision agents
// sort with it.
#pragma once

#include <cstring>
#include <cstdint>
#include <utility>

namespace hk {

// Sorts items[lo..hi] (inclusive) by `less`: middle-element pivot, Hoare partition,
// recursion on the left part and iteration on the right one.
template <typename T, typename Less>
void quickSortRecursive(T* items, int lo, int hi, Less less)
{
    while (lo < hi) {
        const T pivot = items[(lo + hi) >> 1];
        int i = lo;
        int j = hi;
        do {
            while (less(items[i], pivot))
                ++i;
            while (less(pivot, items[j]))
                --j;
            if (i <= j) {
                if (i != j)
                    std::swap(items[i], items[j]);
                ++i;
                --j;
            }
        } while (i <= j);
        if (lo < j)
            quickSortRecursive(items, lo, j, less);
        lo = i;
    }
}

// A pair of shape keys (first, second), ordered by first and then second.
struct ShapeKeyPair {
    std::uint32_t first;
    std::uint32_t second;
};

// A 32-byte record led by an unsigned sort key (a child box ordered along an axis).
struct SortKeyRecord32 {
    std::uint32_t sortKey;
    std::uint32_t payload[7];
};
static_assert(sizeof(SortKeyRecord32) == 32);

// Where an item goes in the order of a key.
struct SortKeyIndex {
    std::uint32_t sortKey;
    std::uint32_t index;
};

// The instantiations the binary contains.
void quickSort(std::uint32_t* items, int lo, int hi);
void quickSort(ShapeKeyPair* items, int lo, int hi);
void quickSort(SortKeyRecord32* items, int lo, int hi);
void quickSort(SortKeyIndex* items, int lo, int hi);

// Stable sort of `items` by their top 16 bits (two 8-bit counting passes through `buffer`,
// which must hold `count` entries). The result ends up back in `items`.
void radixSort16(std::uint32_t* items, int count, std::uint32_t* buffer);

// A float's bits mapped so that unsigned order matches float order.
inline std::uint32_t orderedFloatBits(float value)
{
    std::uint32_t bits;
    static_assert(sizeof(bits) == sizeof(value));
    std::memcpy(&bits, &value, sizeof(bits));
    return (bits & 0x80000000u) ? ~bits : (bits | 0x80000000u);
}

} // namespace hk

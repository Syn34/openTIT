// hkAlgorithm::quickSortRecursive instantiations (see hkAlgorithm.h).
#include "middleware/havok/hkAlgorithm.h"

namespace hk {

// @func 0x008B7BB8 hkAlgorithm::quickSortRecursive<unsigned int>
void quickSort(std::uint32_t* items, int lo, int hi)
{
    quickSortRecursive(items, lo, hi, [](std::uint32_t a, std::uint32_t b) { return a < b; });
}

// @func 0x008DD940 hkAlgorithm::quickSortRecursive<hkpShapeKeyPair>
void quickSort(ShapeKeyPair* items, int lo, int hi)
{
    quickSortRecursive(items, lo, hi, [](const ShapeKeyPair& a, const ShapeKeyPair& b) {
        return a.first < b.first || (a.first == b.first && a.second < b.second);
    });
}

// @func 0x0091FC88 hkAlgorithm::quickSortRecursive<key and index> (by hkpEntityAabbUtil)
void quickSort(SortKeyIndex* items, int lo, int hi)
{
    quickSortRecursive(items, lo, hi,
                       [](const SortKeyIndex& a, const SortKeyIndex& b) { return a.sortKey < b.sortKey; });
}

// @func 0x008DE008 hkAlgorithm::quickSortRecursive<32-byte keyed record>
void quickSort(SortKeyRecord32* items, int lo, int hi)
{
    quickSortRecursive(items, lo, hi,
                       [](const SortKeyRecord32& a, const SortKeyRecord32& b) { return a.sortKey < b.sortKey; });
}

} // namespace hk

namespace hk {

// @func 0x00A7A400 hkRadixSort::sort16
// NOTE: the console requires a count that is a multiple of 4 (its loops are unrolled).
void radixSort16(std::uint32_t* items, int count, std::uint32_t* buffer)
{
    auto pass = [count](const std::uint32_t* from, std::uint32_t* to, int shift) {
        int offsets[256] = {};
        for (int i = 0; i < count; ++i)
            ++offsets[(from[i] >> shift) & 0xFF];
        int total = 0;
        for (int& offset : offsets) {
            const int n = offset;
            offset = total;
            total += n;
        }
        for (int i = 0; i < count; ++i)
            to[offsets[(from[i] >> shift) & 0xFF]++] = from[i];
    };
    pass(items, buffer, 16);
    pass(buffer, items, 24);
}

} // namespace hk

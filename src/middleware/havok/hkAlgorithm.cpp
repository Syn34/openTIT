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

// @func 0x008DE008 hkAlgorithm::quickSortRecursive<32-byte keyed record>
void quickSort(SortKeyRecord32* items, int lo, int hi)
{
    quickSortRecursive(items, lo, hi,
                       [](const SortKeyRecord32& a, const SortKeyRecord32& b) { return a.sortKey < b.sortKey; });
}

} // namespace hk

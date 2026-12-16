// hk1AxisSweep: overlap search between two lists of integer boxes sorted along x.
#pragma once

#include <cstdint>
#include <vector>

namespace hk {

struct Aabb;

namespace OneAxisSweep {

// A box in ordered-integer space (see orderedFloatBits) with the key of what it bounds.
// Lists end with a sentinel whose min.x is 0xFFFFFFFF.
struct AabbInt {
    std::uint32_t min[3];
    std::uint32_t key;
    std::uint32_t max[3];
    std::uint32_t pad;
};
static_assert(sizeof(AabbInt) == 32);

struct KeyPair {
    std::uint32_t keyA;
    std::uint32_t keyB;
};

AabbInt makeAabbInt(const Aabb& aabb, std::uint32_t key);
AabbInt sentinel();

// Every overlapping pair (keyA, keyB) between a[0..numA) and b[0..numB) (both sorted by
// min.x, both followed by sentinels). At most maxPairs are written; the rest are counted
// in numSkipped. Returns the number written.
int collide(const AabbInt* a, int numA, const AabbInt* b, int numB, KeyPair* pairsOut, int maxPairs,
            int& numSkipped);

} // namespace OneAxisSweep
} // namespace hk

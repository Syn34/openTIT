#include "middleware/havok/hk1AxisSweep.h"
#include "middleware/havok/hkAlgorithm.h"
#include "middleware/havok/hkConvexShape.h"

namespace hk::OneAxisSweep {

namespace {

bool overlapsYZ(const AabbInt& a, const AabbInt& b)
{
    return a.min[1] <= b.max[1] && b.min[1] <= a.max[1] && a.min[2] <= b.max[2] && b.min[2] <= a.max[2];
}

} // namespace

AabbInt makeAabbInt(const Aabb& aabb, std::uint32_t key)
{
    AabbInt box{};
    box.min[0] = orderedFloatBits(aabb.min.x);
    box.min[1] = orderedFloatBits(aabb.min.y);
    box.min[2] = orderedFloatBits(aabb.min.z);
    box.max[0] = orderedFloatBits(aabb.max.x);
    box.max[1] = orderedFloatBits(aabb.max.y);
    box.max[2] = orderedFloatBits(aabb.max.z);
    box.key = key;
    return box;
}

AabbInt sentinel()
{
    AabbInt box{};
    for (int i = 0; i < 3; ++i) {
        box.min[i] = 0xFFFFFFFFu;
        box.max[i] = 0xFFFFFFFFu;
    }
    box.key = 0xFFFFFFFFu;
    return box;
}

// @func 0x00A79988 hk1AxisSweep::collide
// Walks both lists in min.x order: the box that starts first is tested against every box of
// the other list that starts before it ends (the sentinels stop the scan).
// NOTE: the console unrolls the inner scan four boxes at a time; same result.
int collide(const AabbInt* a, int numA, const AabbInt* b, int numB, KeyPair* pairsOut, int maxPairs,
            int& numSkipped)
{
    numSkipped = 0;
    int written = 0;
    auto emit = [&](std::uint32_t keyA, std::uint32_t keyB) {
        if (written < maxPairs)
            pairsOut[written++] = {keyA, keyB};
        else
            ++numSkipped;
    };
    while (numA > 0 && numB > 0) {
        if (a->min[0] > b->min[0]) {
            // b starts first: every a starting before b ends.
            for (const AabbInt* other = a; other->min[0] <= b->max[0]; ++other) {
                if (overlapsYZ(*other, *b))
                    emit(other->key, b->key);
            }
            ++b;
            --numB;
        } else {
            for (const AabbInt* other = b; other->min[0] <= a->max[0]; ++other) {
                if (overlapsYZ(*a, *other))
                    emit(a->key, other->key);
            }
            ++a;
            --numA;
        }
    }
    return written;
}

} // namespace hk::OneAxisSweep

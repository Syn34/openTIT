// hkgpMesh helpers: the sort orderings its simplification and hull code use.
#pragma once

#include "middleware/havok/hkMath.h"

namespace hk::gpmesh {

// Points ordered by x, then y, then z (used to sort and weld vertices).
bool lexicographicLess(const Vector4& a, const Vector4& b);

// Work entries ordered by a float key. NOTE: the entry types are not identified;
// the console compares the float at +0x10 (CostAt16) / +0x4 (KeyAt4) of each.
struct CostAt16Entry {
    float pad[4];
    float cost;   // +0x10
};
struct KeyAt4Entry {
    float pad;
    float key;    // +0x04
};
bool costLess(const CostAt16Entry& a, const CostAt16Entry& b);
bool keyLess(const KeyAt4Entry& a, const KeyAt4Entry& b);

} // namespace hk::gpmesh

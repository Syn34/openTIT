// hkgpMesh sort orderings; see hkgpMesh.h.
#include "middleware/havok/hkgpMesh.h"

namespace hk::gpmesh {

// @func 0x00A12268 hkgpMesh lexicographic vertex ordering (sort predicate)
bool lexicographicLess(const Vector4& a, const Vector4& b)
{
    if (a.x != b.x)
        return a.x < b.x;
    if (a.y != b.y)
        return a.y < b.y;
    return a.z < b.z;
}

// @func 0x00A12218 hkgpMesh ordering by the cost at +0x10 (sort predicate)
bool costLess(const CostAt16Entry& a, const CostAt16Entry& b) { return a.cost < b.cost; }

// @func 0x00A12240 hkgpMesh ordering by the key at +0x4 (sort predicate)
bool keyLess(const KeyAt4Entry& a, const KeyAt4Entry& b) { return a.key < b.key; }

} // namespace hk::gpmesh

// hkpMoppCode: a bounding-volume tree over a shape's children, compiled into byte code.
// Every inner node is an instruction that splits space along an axis (or along the sum /
// difference of two or three axes) and says where each half continues; the leaves are
// instructions carrying shape keys. The queries below interpret that code: each keeps
// its own box or segment in the coordinates of the current node (0..255 per axis) and
// follows the branches it touches.
#pragma once
#include <cstdint>
#include <vector>

#include "middleware/havok/hkMath.h"
#include "middleware/havok/hkShapeContainer.h"

namespace hk {

struct MoppCode {
    enum BuildType : std::uint8_t { BuiltWithChunkSubdivision = 0, BuiltWithoutChunkSubdivision = 1 };

    // Code space is (point - offset) * scale: 24-bit fixed point, of which the root
    // node sees the top 8 bits.
    Vector4 offset;                         // +0x10
    float scale = 1.0f;                     // +0x1C (the offset's w)
    const std::uint8_t* data = nullptr;     // +0x20
    int size = 0;                           // +0x24
    std::uint8_t buildType = BuiltWithChunkSubdivision;   // +0x2C: anything else cannot go on an SPU
};

namespace mopp {

// Keys of the leaves whose volumes a box touches, in code order. The box has the given
// half extents around the origin of `obbToMopp` and is grown by `tolerance`.
void queryObb(const MoppCode& code, const Transform& obbToMopp, const Vector4& halfExtents, float tolerance,
              std::vector<ShapeKey>& hits);
// The same for an axis-aligned box in the code's frame.
void queryAabb(const MoppCode& code, const Aabb& aabb, std::vector<ShapeKey>& hits);

// What a cast does at the leaves. `rays` has a bit per ray (or the single swept box)
// that reached the leaf; the visitor shortens the casts by lowering `earlyOut`.
class CastVisitor {
public:
    virtual ~CastVisitor() = default;
    virtual void visitLeaf(ShapeKey key, int rays, float* earlyOut) = 0;
};

// Casts one ray from `from` to `to`, nearest leaves first (as far as the tree orders
// them). earlyOut holds the fraction beyond which hits no longer matter.
void castRay(const MoppCode& code, const Vector4& from, const Vector4& to, float earlyOut, CastVisitor& visitor);
// Four rays walking the tree together; `activeRays` selects which take part.
void castRayBundle(const MoppCode& code, const Vector4 (&from)[4], const Vector4 (&to)[4], int activeRays,
                   CastVisitor& visitor);
// A box of the given half extents whose centre moves from `from` to `to`.
void castAabb(const MoppCode& code, const Vector4& from, const Vector4& to, const Vector4& halfExtents,
              CastVisitor& visitor);

} // namespace mopp

} // namespace hk

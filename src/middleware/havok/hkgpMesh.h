// hkgpMesh helpers: the sort orderings its simplification and hull code use.
#pragma once

#include <cstddef>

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

namespace hk::gpconvexhull {

// hkgpConvexHull::BuildConfig: how a convex hull is built from points (the accurate
// inertia tensor computer builds one per convex shape).
// NOTE: flag names follow the Havok SDK's BuildConfig where the order matches; the
// two leading flags and the trailing ones are not identified.
struct BuildConfig {
    BuildConfig();

    std::uint8_t flag0;                 // +0x00
    std::uint8_t flag1;                 // +0x01
    float minCosAngle;                  // +0x04 planes closer than this merge (0.99999)
    std::uint8_t setSourceIndices;      // +0x08
    std::uint8_t buildIndices;          // +0x09 on
    std::uint8_t sortInputs;            // +0x0A
    std::uint8_t buildMassProperties;   // +0x0B on
    std::uint8_t flagC;                 // +0x0C
    std::uint8_t flagD;                 // +0x0D
    std::uint8_t flagE;                 // +0x0E
};

// The part of hkgpConvexHull the inertia computer reads: the hull data block and its
// vertex count.
struct HullData {
    std::uint8_t pad[0x140];
    // Mass properties, valid once buildMassProperties ran (hasMassProperties).
    Vector4 centerOfMass;               // +0x140
    std::uint8_t pad150[0x10];
    Matrix3 inertia;                    // +0x160
    float surfaceArea;                  // +0x190 NOTE: area/volume order inferred
    float volume;                       // +0x194
    std::int32_t numVertices;           // +0x198
    std::uint8_t pad19C[4];
    std::uint32_t dimensions;           // +0x1A0 printed by the missing-mass-properties error
    std::uint8_t hasMassProperties;     // +0x1A4
};
static_assert(offsetof(HullData, numVertices) == 0x198, "hull data layout");
static_assert(offsetof(HullData, hasMassProperties) == 0x1A4, "hull data layout");
struct ConvexHull {
    std::uint8_t pad[8];
    HullData* data;                     // +0x08

    int getNumVertices() const;
    // The mass property getters; each reports an error first when
    // buildMassProperties has not been run (the stale values are still returned).
    float getVolume() const;
    float getSurfaceArea() const;
    const Vector4& getCenterOfMass() const;
    const Matrix3& getWorldInertia() const;

private:
    void checkMassProperties() const;
};

} // namespace hk::gpconvexhull


// A small contact-point cache kept between frames: up to eight points, each identified
// by the pair of feature ids (one per body) it came from.
// NOTE: the Havok class is not identified (it is not hkpGskManifold, which lives in
// hkForwarders.h); it is used by the manifold update at 0x00A81938. Names are descriptive.
#pragma once
#include <cstdint>

namespace hk {

struct FeaturePairCache {
    static constexpr int kMaxPoints = 8;

    struct Point {
        std::uint8_t featureA = 0;
        std::uint8_t featureB = 0;
        std::uint16_t contactPointId = 0;
    };

    // Adds `point` unless the cache is full or already holds a point from the same pair
    // of features; returns its index, or -1 when nothing was added.
    int addPoint(const Point& point);
    // Removes point `index`; the last point takes its place. The cached point set then
    // counts as changed.
    void removePoint(int index);

    Point m_points[kMaxPoints];          // +0x00
    std::uint8_t pad20 = 0;
    std::uint8_t m_numPoints = 0;        // +0x21
    std::uint8_t m_pointsValid = 0;      // +0x22
};

} // namespace hk

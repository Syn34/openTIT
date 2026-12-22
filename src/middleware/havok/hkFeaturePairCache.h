// The point list of the box-box agent's manifold (hkpBoxBoxManifold, see hkBoxBoxAgent3.h):
// up to eight points kept between frames, each identified by the pair of feature ids (one
// per body) it came from.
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
    // Removes point `index`; the last point takes its place. The point set is then no
    // longer complete.
    void removePoint(int index);

    Point m_points[kMaxPoints];          // +0x00
    std::uint8_t m_faceVertexFeatureCount = 0;   // +0x20 points that are not edge against edge
    std::uint8_t m_numPoints = 0;        // +0x21
    std::uint8_t m_isComplete = 0;       // +0x22 the points span the whole contact area
};

} // namespace hk

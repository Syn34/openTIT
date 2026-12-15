// Closest points between two lines / two segments (both given as start + direction).
// NOTE: these routines sit in the NavPower part of the image but are called from Havok's
// collision code (agents and geometry utilities).
#pragma once

#include <cstdint>

#include "middleware/navpower/NavSmall.h"

namespace navpower::geom {

using small::Vec3;

struct LineLineResult {
    float distanceSq;  // squared distance between the two closest points
    float paramA;      // closest point = startA + dirA * paramA
    float paramB;
    Vec3 pointA;
    Vec3 pointB;
};
// Closest points of two infinite lines. Returns true when the lines are (nearly) parallel;
// then paramA is 0.
bool ClosestPointsLineLine(const Vec3& startA, const Vec3& dirA, const Vec3& startB, const Vec3& dirB,
                           LineLineResult* out);

struct SegmentSegmentResult {
    Vec3 pointA;      // closest point on segment A
    Vec3 aMinusB;     // pointA - pointB
    float distanceSq;
    float paramA;     // in [0, 1]
    float paramB;     // in [0, 1]
};
// Flags returned by ClosestPointsSegmentSegment: which parameters were clamped.
enum SegmentClampFlags : uint32_t {
    kClampedAtEndA = 1,    // paramA = 1
    kClampedAtStartA = 2,  // paramA = 0
    kClampedAtEndB = 4,    // paramB = 1
    kClampedAtStartB = 8,  // paramB = 0
};
// Closest points of the segments startA + dirA * [0,1] and startB + dirB * [0,1].
uint32_t ClosestPointsSegmentSegment(const Vec3& startA, const Vec3& dirA, const Vec3& startB, const Vec3& dirB,
                                     SegmentSegmentResult* out);

}  // namespace navpower::geom

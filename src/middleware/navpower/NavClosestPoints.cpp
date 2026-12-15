#include "middleware/navpower/NavClosestPoints.h"

#include <cmath>

namespace navpower::geom {

namespace {
constexpr float kParallelEpsilon = 9.536743e-07f;  // 2^-20
float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 Sub(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 MulAdd(const Vec3& p, const Vec3& d, float t) { return {p.x + d.x * t, p.y + d.y * t, p.z + d.z * t}; }
}  // namespace

// @func 0x00A7A010 ClosestPointsLineLine
bool ClosestPointsLineLine(const Vec3& startA, const Vec3& dirA, const Vec3& startB, const Vec3& dirB,
                           LineLineResult* out) {
    const Vec3 ab = Sub(startB, startA);
    const float aa = Dot(dirA, dirA), ab_ = Dot(dirA, dirB), bb = Dot(dirB, dirB);
    const float da = Dot(dirA, ab), db = Dot(dirB, ab);
    const float denom = aa * bb - ab_ * ab_;
    bool parallel = true;
    float s = 0.0f;
    if ((ab_ * ab_ + std::fabs(aa * bb)) * kParallelEpsilon < std::fabs(denom)) {
        s = (da * bb - ab_ * db) / denom;
        parallel = false;
    }
    const float t = (ab_ * s - db) / bb;
    out->paramA = s;
    out->paramB = t;
    out->pointA = MulAdd(startA, dirA, s);
    out->pointB = MulAdd(startB, dirB, t);
    const Vec3 d = Sub(out->pointA, out->pointB);
    out->distanceSq = Dot(d, d);
    return parallel;
}

// @func 0x00A7A1A0 ClosestPointsSegmentSegment
uint32_t ClosestPointsSegmentSegment(const Vec3& startA, const Vec3& dirA, const Vec3& startB, const Vec3& dirB,
                                     SegmentSegmentResult* out) {
    const Vec3 ab = Sub(startB, startA);
    const float aa = Dot(dirA, dirA), ab_ = Dot(dirA, dirB), bb = Dot(dirB, dirB);
    const float da = Dot(dirA, ab), db = Dot(dirB, ab);
    const float denom = std::fabs(aa * bb - ab_ * ab_);
    const float numer = da * bb - ab_ * db;

    // Best parameter on A for the infinite lines, clamped to the segment.
    uint32_t flags;
    float s;
    if (numer * denom >= denom * denom) {
        s = 1.0f;
        flags = kClampedAtEndA;
    } else if (numer <= 0.0f) {
        s = 0.0f;
        flags = kClampedAtStartA;
    } else if ((aa * bb + ab_ * ab_) * kParallelEpsilon >= denom) {
        s = 1.0f;  // NOTE: (nearly) parallel segments start from the end of A
        flags = kClampedAtEndA;
    } else {
        s = numer / denom;
        flags = 0;
    }

    // Matching parameter on B; when it leaves the segment, clamp it and redo A for it.
    const float tNumer = ab_ * s - db;
    float t;
    bool redoA = true;
    if (bb <= tNumer) {
        t = 1.0f;
        flags = kClampedAtEndB;
    } else if (tNumer <= 0.0f) {
        t = 0.0f;
        flags = kClampedAtStartB;
    } else {
        t = tNumer / bb;
        redoA = false;
    }
    if (redoA) {
        const float sNumer = ab_ * t + da;
        if (sNumer <= 0.0f) {
            s = 0.0f;
            flags |= kClampedAtStartA;
        } else if (aa <= sNumer) {
            s = 1.0f;
            flags |= kClampedAtEndA;
        } else {
            s = sNumer / aa;
        }
    }

    out->paramA = s;
    out->paramB = t;
    out->pointA = MulAdd(startA, dirA, s);
    out->aMinusB = Sub(out->pointA, MulAdd(startB, dirB, t));
    out->distanceSq = Dot(out->aMinusB, out->aMinusB);
    return flags;
}

}  // namespace navpower::geom

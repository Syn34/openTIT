// hkcdGsk / hkpGskCache; see hkGsk.h.
//
// NOTE: the console solver (0x009A3630) is a hand-unrolled state machine over the feature
// shapes (vertex-vertex ... vertex-face, edge-edge) with SIMD case code. The port solves the
// same problem with a plain GJK on the Minkowski difference of the cores, tracking which
// vertex of each shape every simplex point came from, and turns the final simplex back into
// the (dimA, dimB) feature form the cache stores.
#include "middleware/havok/hkGsk.h"
#include "middleware/havok/hkConvexPolytope.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "middleware/havok/hkCollisionAgents.h"
#include "middleware/havok/hkConstraintOwner.h"

namespace hk {

namespace {

constexpr int kNoCapDim = 15;

// A shape with more than three collision spheres may use any feature size.
int featureCap(const ConvexShape& shape)
{
    const int spheres = shape.getNumCollisionSpheres();
    return spheres > 3 ? kNoCapDim : spheres;
}

Vector4 negated(const Vector4& v) { return {-v.x, -v.y, -v.z, 0.0f}; }

Vector4 vertexOf(const ConvexShape& shape, std::uint16_t id)
{
    Vector4 vertex;
    shape.convertVertexIdsToVertices(&id, 1, &vertex);
    return vertex;
}

} // namespace

// @func 0x009A73E8 hkpGskCache::init
void GskFeatureCache::init(const ConvexShape& shapeA, const ConvexShape& shapeB, const Transform& aTb)
{
    const Vector4 firstA = vertexOf(shapeA, 0);
    const Vector4 firstB = transformedPos(aTb, vertexOf(shapeB, 0));

    // A's support point towards B, then B's support point back towards it.
    Vector4 supportA;
    shapeA.getSupportingVertex(firstB - firstA, supportA);
    const Vector4 towardsA = aTb.rotation.multiplyTransposed(firstB - supportA);
    Vector4 supportB;
    shapeB.getSupportingVertex(negated(towardsA), supportB);

    vertices[0] = std::uint16_t(vertexId(supportA));
    vertices[1] = std::uint16_t(vertexId(supportB));
    vertices[2] = 0;
    vertices[3] = 0;
    dimA = 1;
    dimB = 1;
    setMaxDims(featureCap(shapeA), featureCap(shapeB));
    flags = 0;
}

// @func 0x009A76F4 hkpGskCache::initTriangle
void GskFeatureCache::initForTriangle(const ConvexShape& shapeA, const ConvexShape& shapeB, const Transform& aTb)
{
    // An extruded triangle (six collision spheres instead of three) is a general hull.
    if (shapeB.getNumCollisionSpheres() > 3) {
        init(shapeA, shapeB, aTb);
        return;
    }

    // The whole triangle is B's feature; A starts at its support point along the
    // triangle's normal, turned to the side of A's first vertex.
    // NOTE: the console takes the support point along the normal that points at A (A's
    // far side); kept as is, the solver moves to the right feature on its first step.
    static const std::uint16_t kCorners[3] = {0, 1, 2};
    Vector4 corners[3];
    shapeB.convertVertexIdsToVertices(kCorners, 3, corners);
    const Vector4 p0 = transformedPos(aTb, corners[0]);
    const Vector4 p1 = transformedPos(aTb, corners[1]);
    const Vector4 p2 = transformedPos(aTb, corners[2]);
    Vector4 normal = (p1 - p0).cross(p2 - p1);
    const Vector4 firstA = vertexOf(shapeA, 0);
    if (normal.dot3(firstA - p0) < 0.0f)
        normal = negated(normal);

    Vector4 supportA;
    shapeA.getSupportingVertex(normal, supportA);

    vertices[0] = std::uint16_t(vertexId(supportA));
    vertices[1] = 0;
    vertices[2] = 1;
    vertices[3] = 2;
    dimA = 1;
    dimB = 3;
    setMaxDims(featureCap(shapeA), 3);
    flags = 0;
}

namespace gsk {

void Simplex::load(const GskFeatureCache& cache, const ConvexShape& shapeA, const ConvexShape& shapeB)
{
    dimA = cache.dimA;
    dimB = cache.dimB;
    maxDimA = cache.maxDimA();
    maxDimB = cache.maxDimB();
    computePenetration = false;
    featureChanged = false;
    shapeA.convertVertexIdsToVertices(cache.vertices, dimA, verticesA);
    shapeB.convertVertexIdsToVertices(cache.vertices + dimA, dimB, verticesB);
}

// @func 0x0099EB38 hkcdGsk::storeFeature
// A point against a triangle and two edges have a normal of their own, turned to the side `direction` is on; so
// do two points that are apart. Everything else, and edges that are nearly parallel, takes `direction`.
// @func 0x0099ED38 hkcdGsk feature separation (NOTE: name not recovered)
bool featureSeparation(int dimA, int dimB, const Vector4* a, const Vector4* b, const Vector4& direction,
                       Vector4& normalAndDistanceOut, Vector4& pointOnAOut)
{
    constexpr float kTiny = 1e-3f;
    const auto towards = [&direction](const Vector4& v) {
        const float scale = (v.dot3(direction) < 0.0f ? -1.0f : 1.0f) / std::sqrt(v.lengthSquared3());
        return Vector4{v.x * scale, v.y * scale, v.z * scale, 0.0f};
    };
    Vector4 normal{direction.x, direction.y, direction.z, 0.0f};
    const Vector4 apart = a[0] - b[0];
    pointOnAOut = a[0];
    switch (dimA * 4 + dimB) {
    case 1 * 4 + 1:
        if (apart.lengthSquared3() > kTiny * std::fabs(direction.dot3(apart)))
            normal = towards(apart);
        break;
    case 1 * 4 + 2: break;
    case 1 * 4 + 3: {
        const Vector4 face = (b[1] - b[0]).cross(b[2] - b[0]);
        if (face.lengthSquared3() > 0.0f)
            normal = towards(face);
        break;
    }
    case 2 * 4 + 1: pointOnAOut = b[0] + normal * normal.dot3(apart); break;
    case 3 * 4 + 1: {
        const Vector4 face = (a[1] - a[0]).cross(a[2] - a[0]);
        if (face.lengthSquared3() > 0.0f)
            normal = towards(face);
        pointOnAOut = b[0] + normal * normal.dot3(apart);
        break;
    }
    case 2 * 4 + 2: {
        const Vector4 edgeA = a[1] - a[0], edgeB = b[1] - b[0];
        const Vector4 across = edgeA.cross(edgeB);
        const float aa = edgeA.lengthSquared3(), bb = edgeB.lengthSquared3(), ab = edgeA.dot3(edgeB);
        const float determinant = aa * bb - ab * ab;
        if (across.lengthSquared3() * kTiny > (aa + bb) * (aa + bb) * 1e-9f)
            normal = towards(across);
        if (determinant > 1e-6f * aa * bb) {
            const float t = (ab * edgeB.dot3(apart) - bb * edgeA.dot3(apart)) / determinant;
            pointOnAOut = a[0] + edgeA * std::clamp(t, 0.0f, 1.0f);
        }
        break;
    }
    default: return false;
    }
    pointOnAOut.w = 0.0f;
    normalAndDistanceOut = normal;
    normalAndDistanceOut.w = normal.dot3(apart);
    return true;
}

void storeFeature(const Simplex& simplex, GskFeatureCache& cache)
{
    auto storeSorted = [](const Vector4* points, int count, std::uint16_t* out) {
        for (int i = 0; i < count; ++i)
            out[i] = std::uint16_t(vertexId(points[i]));
        std::sort(out, out + count, [](std::uint16_t a, std::uint16_t b) { return a > b; });
    };
    cache.dimA = std::uint8_t(simplex.dimA);
    cache.dimB = std::uint8_t(simplex.dimB);
    storeSorted(simplex.verticesA, simplex.dimA, cache.vertices);
    storeSorted(simplex.verticesB, simplex.dimB, cache.vertices + simplex.dimA);
}

namespace {

// One point of the Minkowski difference A - B (in A's space) with the vertices it came
// from (each in its own shape's space, w = id).
struct SupportPair {
    Vector4 a;
    Vector4 b;
    Vector4 w;
};

struct Problem {
    const ConvexShape& shapeA;
    const ConvexShape& shapeB;
    const Transform& aTb;

    SupportPair pair(const Vector4& a, const Vector4& b) const
    {
        SupportPair p{a, b, a - transformedPos(aTb, b)};
        p.w.w = 0.0f;
        return p;
    }
    // The point of A - B furthest along `direction`.
    SupportPair support(const Vector4& direction) const
    {
        Vector4 a;
        Vector4 b;
        shapeA.getSupportingVertex(direction, a);
        shapeB.getSupportingVertex(negated(aTb.rotation.multiplyTransposed(direction)), b);
        return pair(a, b);
    }
};

// Solves the k x k (k <= 3) symmetric system m * x = r; false when singular. (In double precision: the
// edges of thin, wide shapes differ a thousandfold in length, and the products square that.)
// `flatness` is how small the determinant may be against the product of the diagonal.
bool solve(int k, const double m[3][3], const double r[3], double x[3], double flatness = 1e-12)
{
    if (k == 1) {
        if (std::fabs(m[0][0]) < 1e-12)
            return false;
        x[0] = r[0] / m[0][0];
        return true;
    }
    if (k == 2) {
        const double det = m[0][0] * m[1][1] - m[0][1] * m[1][0];
        if (std::fabs(det) < flatness * (m[0][0] * m[1][1] + 1e-30))
            return false;
        x[0] = (r[0] * m[1][1] - m[0][1] * r[1]) / det;
        x[1] = (m[0][0] * r[1] - r[0] * m[1][0]) / det;
        return true;
    }
    const double c00 = m[1][1] * m[2][2] - m[1][2] * m[2][1];
    const double c01 = m[1][2] * m[2][0] - m[1][0] * m[2][2];
    const double c02 = m[1][0] * m[2][1] - m[1][1] * m[2][0];
    const double det = m[0][0] * c00 + m[0][1] * c01 + m[0][2] * c02;
    if (std::fabs(det) < flatness * (m[0][0] * m[1][1] * m[2][2] + 1e-30))
        return false;
    // Cramer's rule.
    double inv[3][3];
    inv[0][0] = c00;
    inv[1][0] = c01;
    inv[2][0] = c02;
    inv[0][1] = m[0][2] * m[2][1] - m[0][1] * m[2][2];
    inv[1][1] = m[0][0] * m[2][2] - m[0][2] * m[2][0];
    inv[2][1] = m[0][1] * m[2][0] - m[0][0] * m[2][1];
    inv[0][2] = m[0][1] * m[1][2] - m[0][2] * m[1][1];
    inv[1][2] = m[0][2] * m[1][0] - m[0][0] * m[1][2];
    inv[2][2] = m[0][0] * m[1][1] - m[0][1] * m[1][0];
    for (int i = 0; i < 3; ++i)
        x[i] = (inv[i][0] * r[0] + inv[i][1] * r[1] + inv[i][2] * r[2]) / det;
    return true;
}

// The point of the simplex's hull closest to the origin. The simplex is reduced to the
// smallest sub-simplex that contains that point (its barycentric weights all positive).
// When that is the whole simplex, there is nothing better and the parts need no look - unless it is so flat that
// the answer may be off. Only parts with the point `mustHave` are looked at (-1: all).
Vector4 closestOnSimplex(SupportPair* points, int& count, float* weightsOut, int mustHave = -1)
{
    const int whole = (1 << count) - 1;
    const int required = mustHave < 0 ? 0 : 1 << mustHave;
    int bestMask = 0;
    float bestWeights[4] = {};
    float bestDistance = 0.0f;
    Vector4 best;
    constexpr double kFlat = 1e-5;
    for (int turn = 0; turn <= whole; ++turn) {
        const bool isWholeFirst = turn == 0;
        const int mask = isWholeFirst ? whole : turn;
        if ((mask & required) != required)
            continue;
        int members[4];
        int k = 0;
        for (int i = 0; i < count; ++i) {
            if (mask & (1 << i))
                members[k++] = i;
        }
        // Affine hull: v = p0 + sum mu_i (p_i - p0), v orthogonal to every edge.
        const Vector4& base = points[members[0]].w;
        double lambda[4] = {1.0, 0.0, 0.0, 0.0};
        if (k > 1) {
            Vector4 edges[3];
            for (int i = 1; i < k; ++i)
                edges[i - 1] = points[members[i]].w - base;
            const auto dot = [](const Vector4& p, const Vector4& q) {
                return double(p.x) * q.x + double(p.y) * q.y + double(p.z) * q.z;
            };
            double m[3][3];
            double r[3];
            for (int i = 0; i < k - 1; ++i) {
                for (int j = 0; j < k - 1; ++j)
                    m[i][j] = dot(edges[i], edges[j]);
                r[i] = -dot(edges[i], base);
            }
            double mu[3];
            if (!solve(k - 1, m, r, mu, isWholeFirst ? kFlat : 1e-12))
                continue;
            lambda[0] = 1.0;
            for (int i = 1; i < k; ++i) {
                lambda[i] = mu[i - 1];
                lambda[0] -= mu[i - 1];
            }
        }
        bool inside = true;
        for (int i = 0; i < k; ++i)
            inside = inside && lambda[i] > 0.0;
        if (!inside)
            continue;
        double sum[3] = {};
        for (int i = 0; i < k; ++i) {
            const Vector4& corner = points[members[i]].w;
            sum[0] += corner.x * lambda[i];
            sum[1] += corner.y * lambda[i];
            sum[2] += corner.z * lambda[i];
        }
        const Vector4 v{float(sum[0]), float(sum[1]), float(sum[2]), 0.0f};
        const float distance = v.lengthSquared3();
        if (bestMask == 0 || distance < bestDistance) {
            bestMask = mask;
            bestDistance = distance;
            best = v;
            std::transform(lambda, lambda + k, bestWeights, [](double weight) { return float(weight); });
        }
        if (isWholeFirst)
            break;
    }
    if (bestMask == 0 && mustHave >= 0)
        return closestOnSimplex(points, count, weightsOut);
    if (bestMask == 0) {
        // Every sub-simplex degenerate: keep the nearest single point.
        int nearest = 0;
        for (int i = 1; i < count; ++i) {
            if (points[i].w.lengthSquared3() < points[nearest].w.lengthSquared3())
                nearest = i;
        }
        points[0] = points[nearest];
        count = 1;
        weightsOut[0] = 1.0f;
        return points[0].w;
    }
    int kept = 0;
    for (int i = 0; i < count; ++i) {
        if (bestMask & (1 << i))
            points[kept++] = points[i];
    }
    count = kept;
    std::copy(bestWeights, bestWeights + kept, weightsOut);
    return best;
}

bool sameVertex(const Vector4& p, const Vector4& q) { return vertexId(p) == vertexId(q); }

// Turns the simplex points into the (dimA, dimB) feature form: the distinct vertices of
// each shape. Points are dropped from the end while the feature is too big.
void toFeature(const SupportPair* points, int count, Simplex& simplex)
{
    for (int used = count; used > 0; --used) {
        int dimA = 0;
        int dimB = 0;
        Vector4 a[4];
        Vector4 b[4];
        for (int i = 0; i < used; ++i) {
            if (std::none_of(a, a + dimA, [&](const Vector4& v) { return sameVertex(v, points[i].a); }))
                a[dimA++] = points[i].a;
            if (std::none_of(b, b + dimB, [&](const Vector4& v) { return sameVertex(v, points[i].b); }))
                b[dimB++] = points[i].b;
        }
        if (dimA + dimB > 4 && used > 1)
            continue;
        bool changed = dimA != simplex.dimA || dimB != simplex.dimB;
        for (int i = 0; !changed && i < dimA; ++i)
            changed = std::none_of(simplex.verticesA, simplex.verticesA + simplex.dimA,
                                   [&](const Vector4& v) { return sameVertex(v, a[i]); });
        for (int i = 0; !changed && i < dimB; ++i)
            changed = std::none_of(simplex.verticesB, simplex.verticesB + simplex.dimB,
                                   [&](const Vector4& v) { return sameVertex(v, b[i]); });
        simplex.featureChanged = simplex.featureChanged || changed;
        simplex.dimA = dimA;
        simplex.dimB = dimB;
        std::copy(a, a + dimA, simplex.verticesA);
        std::copy(b, b + dimB, simplex.verticesB);
        return;
    }
}

// The first simplex point: the cached feature's first vertex of each shape.
SupportPair startPair(const Problem& problem, const Simplex& simplex)
{
    if (simplex.dimA > 0 && simplex.dimB > 0)
        return problem.pair(simplex.verticesA[0], simplex.verticesB[0]);
    Vector4 a;
    Vector4 b;
    problem.shapeA.getFirstVertex(a);
    problem.shapeB.getFirstVertex(b);
    return problem.pair(a, b);
}

constexpr int kMaxIterations = 64;
constexpr float kRelativeTolerance = 1e-6f;


bool penetration(const ConvexShape& shapeA, const ConvexShape& shapeB, const Transform& aTb, const Simplex& start,
                 float epsilon, Vector4& normalAndDistanceOut, Simplex& featureOut, Vector4* closestOnA);

// The point of A's core at the closest approach, from the final simplex.
// NOTE: the console takes a lone vertex of A as it is, steps from a lone vertex of B along the normal, and only
// falls back on the simplex's own point otherwise; the weights give the same point in every case.
// @func 0x0099ECC4 hkcdGsk closest point output
Vector4 nearestPointOnA(const SupportPair* points, int count, const float* weights)
{
    Vector4 a{0.0f, 0.0f, 0.0f, 0.0f};
    for (int i = 0; i < count; ++i)
        a = a + points[i].a * weights[i];
    a.w = 0.0f;
    return a;
}

// The GJK run behind getClosestFeature and getClosestPoint. `closestOnA` (optional) gets
// the point of A's core nearest to B's core, in A's space.
int solveClosest(Simplex& simplex, const ConvexShape& shapeA, const ConvexShape& shapeB, const Transform& aTb,
                 Vector4& normalAndDistanceOut, Vector4* closestOnA)
{
    const Problem problem{shapeA, shapeB, aTb};
    SupportPair points[4];
    int count = 1;
    points[0] = startPair(problem, simplex);

    // Any other vertices of the cached feature seed the simplex too.
    for (int i = 1; i < simplex.dimA && count < 4; ++i)
        points[count++] = problem.pair(simplex.verticesA[i], simplex.verticesB[0]);
    for (int i = 1; i < simplex.dimB && count < 4; ++i)
        points[count++] = problem.pair(simplex.verticesA[0], simplex.verticesB[i]);

    float weights[4];
    Vector4 v = closestOnSimplex(points, count, weights);
    bool overlapping = false;
    for (int iteration = 0; iteration < kMaxIterations; ++iteration) {
        const float distanceSquared = v.lengthSquared3();
        if (count == 4 || distanceSquared <= 1e-12f) {
            overlapping = true;
            break;
        }
        const SupportPair next = problem.support(negated(v));
        // Converged: the new point brings the origin no nearer.
        if (distanceSquared - v.dot3(next.w) <= kRelativeTolerance * distanceSquared)
            break;
        bool repeated = false;
        for (int i = 0; i < count; ++i)
            repeated = repeated || (sameVertex(points[i].a, next.a) && sameVertex(points[i].b, next.b));
        if (repeated)
            break;
        SupportPair before[4];
        float weightsBefore[4];
        std::copy(points, points + count, before);
        std::copy(weights, weights + count, weightsBefore);
        const int countBefore = count;
        points[count++] = next;
        const Vector4 nearer = closestOnSimplex(points, count, weights, count - 1);
        if (nearer.lengthSquared3() >= distanceSquared) {   // as good as it gets in single precision
            count = countBefore;
            std::copy(before, before + count, points);
            std::copy(weightsBefore, weightsBefore + count, weights);
            break;
        }
        v = nearer;
    }

    if (overlapping) {
        toFeature(points, count, simplex);
        if (simplex.computePenetration) {
            Simplex feature = simplex;
            penetration(shapeA, shapeB, aTb, simplex, 1e-4f, normalAndDistanceOut, feature, closestOnA);
            simplex = feature;
        }
        return kStatusPenetrating;
    }

    toFeature(points, count, simplex);
    const float distance = std::sqrt(v.lengthSquared3());
    // v = a - b: from B towards A.
    normalAndDistanceOut = v * (1.0f / distance);
    normalAndDistanceOut.w = distance;
    if (closestOnA)
        *closestOnA = nearestPointOnA(points, count, weights);
    return kStatusOk;
}

} // namespace

// @func 0x009A3630 hkcdGsk::getClosestFeature
int getClosestFeature(Simplex& simplex, const ConvexShape& shapeA, const ConvexShape& shapeB, const Transform& aTb,
                      Vector4& normalAndDistanceOut)
{
    return solveClosest(simplex, shapeA, shapeB, aTb, normalAndDistanceOut, nullptr);
}

int getClosestFeature(Simplex& simplex, const ConvexShape& shapeA, const ConvexShape& shapeB, const Transform& aTb,
                      Vector4& normalAndDistanceOut, Vector4& closestOnAOut)
{
    return solveClosest(simplex, shapeA, shapeB, aTb, normalAndDistanceOut, &closestOnAOut);
}

// @func 0x0099F330 hkcdGsk::getClosestPoint
bool getClosestPoint(const ClosestPointInput& input, GskFeatureCache& cache, Vector4& normalOut, Vector4& pointOut)
{
    const ConvexShape& shapeA = *input.shapeA;
    const ConvexShape& shapeB = *input.shapeB;
    Simplex simplex;
    simplex.load(cache, shapeA, shapeB);
    simplex.computePenetration = true;

    Vector4 local;
    Vector4 onA{0.0f, 0.0f, 0.0f, 0.0f};
    solveClosest(simplex, shapeA, shapeB, *input.aTb, local, &onA);
    if (simplex.featureChanged)
        storeFeature(simplex, cache);

    const float coreDistance = local.w;
    const float distance = coreDistance - (shapeA.m_radius + shapeB.m_radius);
    normalOut = input.transformA->rotation.multiply(local);
    normalOut.w = distance;
    if (!(input.tolerance > distance))
        return false;
    // On B's surface: from A's core point back across the gap, then out by B's radius.
    const Vector4 onB = onA + local * (shapeB.m_radius - coreDistance);
    pointOut = transformedPos(*input.transformA, onB);
    pointOut.w = 0.0f;
    return true;
}

namespace {

// The GSK problem as a Minkowski support source for the polytope solver.
struct ProblemSupport final : MinkowskiSupport {
    const Problem& problem;
    explicit ProblemSupport(const Problem& p) : problem(p) {}
    void getSupport(const Vector4& direction, Vector4& pointA, Vector4& pointB,
                    Vector4& pointBInA) const override
    {
        const SupportPair p = problem.support(direction);
        pointA = p.a;
        pointB = p.b;
        pointBInA = transformedPos(problem.aTb, p.b);
    }
};

ConvexPolytope::Vertex toVertex(const SupportPair& p)
{
    ConvexPolytope::Vertex v;
    v.position = p.w;
    v.pointA = p.a;
    v.pointB = p.b;
    return v;
}

// A way out along one of A's axes, for shapes the search below cannot deal with: of the six directions the one
// that takes the shortest push. It is never too short, but may be longer than needed.
// @func 0x009B17B0 hkcdGsk::getPenetration, the axis directions (NOTE: name not recovered)
void penetrationAlongAxes(const Problem& problem, Vector4& normalAndDistanceOut, Simplex& featureOut,
                          Vector4* closestOnA)
{
    float best = -3.40282e38f;
    SupportPair deepest;
    for (int axis = 0; axis < 3; ++axis) {
        for (const float sign : {1.0f, -1.0f}) {
            const Vector4 normal{axis == 0 ? sign : 0.0f, axis == 1 ? sign : 0.0f, axis == 2 ? sign : 0.0f, 0.0f};
            // A's lowest point and B's highest one along the normal.
            const SupportPair pair = problem.support(negated(normal));
            const float distance = normal.dot3(pair.w);
            if (distance <= best)
                continue;
            best = distance;
            deepest = pair;
            normalAndDistanceOut = normal;
        }
    }
    normalAndDistanceOut.w = best;
    toFeature(&deepest, 1, featureOut);
    if (closestOnA) {
        *closestOnA = deepest.a;
        closestOnA->w = 0.0f;
    }
}

bool penetration(const ConvexShape& shapeA, const ConvexShape& shapeB, const Transform& aTb, const Simplex& start,
                 float epsilon, Vector4& normalAndDistanceOut, Simplex& featureOut, Vector4* closestOnA)
{
    const Problem problem{shapeA, shapeB, aTb};
    const ProblemSupport support(problem);

    ConvexPolytope::Vertex startVertices[4];
    int numStart = 0;
    for (int i = 0; i < start.dimA; ++i) {
        for (int j = 0; j < start.dimB && numStart < 4; ++j)
            startVertices[numStart++] = toVertex(problem.pair(start.verticesA[i], start.verticesB[j]));
    }

    // ~12 KB: keep it off the stack.
    thread_local ConvexPolytope polytope;
    PenetrationResult result;
    if (!solvePenetration(support, startVertices, numStart, epsilon, polytope, result)) {
        penetrationAlongAxes(problem, normalAndDistanceOut, featureOut, closestOnA);
        return false;
    }

    // The polytope face nearest the origin: A leaves B by moving against its normal.
    normalAndDistanceOut = negated(result.normal);
    normalAndDistanceOut.w = -result.depth;
    SupportPair facePoints[3];
    for (int k = 0; k < 3; ++k)
        facePoints[k] = {result.face[k]->pointA, result.face[k]->pointB, result.face[k]->position};
    toFeature(facePoints, 3, featureOut);
    if (closestOnA) {
        Vector4 a = facePoints[0].a * result.weights.x + facePoints[1].a * result.weights.y +
                    facePoints[2].a * result.weights.z;
        a.w = 0.0f;
        *closestOnA = a;
    }
    return result.converged;
}

} // namespace

// @func 0x009AF638 hkcdGsk::getPenetration
bool getPenetration(const ConvexShape& shapeA, const ConvexShape& shapeB, const Transform& aTb, const Simplex& start,
                    float epsilon, Vector4& normalAndDistanceOut, Simplex& featureOut)
{
    return penetration(shapeA, shapeB, aTb, start, epsilon, normalAndDistanceOut, featureOut, nullptr);
}

} // namespace gsk

// @func 0x009AB160 hkpGskManifold_findFeature
ManifoldMatch matchManifoldPoint(GskManifold& manifold, const GskFeatureCache& feature)
{
    const int numPoints = manifold.m_numContactPoints;
    auto vertexOfPoint = [&](const GskManifold::CachePoint& point, int k) {
        return manifold.m_vertices[point.vertices[k]];
    };

    for (int i = 0; i < numPoints; ++i) {
        GskManifold::CachePoint& point = manifold.m_points[i];
        if (point.dimA != feature.dimA || point.dimB != feature.dimB)
            continue;
        bool same = true;
        for (int k = 0; same && k < point.dimA + point.dimB; ++k)
            same = vertexOfPoint(point, k) == feature.vertices[k];
        if (!same)
            continue;
        if (i != 0)
            std::swap(manifold.m_points[0], point);
        return ManifoldMatch::kFound;
    }

    // A single vertex on one side: a point resting on that same vertex is outdated.
    auto zombify = [](GskManifold::CachePoint& point) {
        point.dimA = 0;
        point.dimB = 0;
        return ManifoldMatch::kZombified;
    };
    const std::uint16_t featureB = feature.vertices[feature.dimA];
    for (int i = 0; i < numPoints; ++i) {
        GskManifold::CachePoint& point = manifold.m_points[i];
        if (feature.dimA == 1 && point.dimA == 1 && vertexOfPoint(point, 0) == feature.vertices[0])
            return zombify(point);
        if (feature.dimB == 1 && point.dimB == 1 && vertexOfPoint(point, point.dimA) == featureB)
            return zombify(point);
    }
    return ManifoldMatch::kNone;
}

namespace {

// Closest points between the A part and the B part of a manifold point's feature.
struct FeatureDistance {
    float distanceSquared = 0.0f;
    bool interior = true;   // the closest points lie inside both parts
    bool supported = true;  // a feature shape the check knows
};

constexpr float kFeatureEpsilon = 1e-6f;

// Point p against segment a-b.
FeatureDistance pointSegment(const Vector4& p, const Vector4& a, const Vector4& b)
{
    const Vector4 ab = b - a;
    const float lengthSquared = ab.lengthSquared3();
    const float t = lengthSquared > 0.0f ? (p - a).dot3(ab) / lengthSquared : 0.0f;
    const Vector4 closest = a + ab * t;
    FeatureDistance result;
    result.distanceSquared = (p - closest).lengthSquared3();
    result.interior = t > 0.0f && t < 1.0f;
    return result;
}

// Point p against triangle a-b-c (distance to the triangle's plane).
FeatureDistance pointTriangle(const Vector4& p, const Vector4& a, const Vector4& b, const Vector4& c)
{
    const Vector4 normal = (b - a).cross(c - a);
    const float normalSquared = normal.lengthSquared3();
    FeatureDistance result;
    if (normalSquared <= kFeatureEpsilon * kFeatureEpsilon) {
        result.interior = false;
        return result;
    }
    const float height = normal.dot3(p - a);
    result.distanceSquared = height * height / normalSquared;
    // Inside when p lies on the inner side of every edge.
    const Vector4 edges[3][2] = {{a, b}, {b, c}, {c, a}};
    for (const auto& edge : edges)
        result.interior = result.interior && (edge[1] - edge[0]).cross(p - edge[0]).dot3(normal) > 0.0f;
    return result;
}

// Segment a0-a1 against segment b0-b1.
FeatureDistance segmentSegment(const Vector4& a0, const Vector4& a1, const Vector4& b0, const Vector4& b1)
{
    const Vector4 da = a1 - a0;
    const Vector4 db = b1 - b0;
    const Vector4 r = a0 - b0;
    const float aa = da.dot3(da), ab = da.dot3(db), bb = db.dot3(db);
    const float ar = da.dot3(r), br = db.dot3(r);
    const float denominator = aa * bb - ab * ab;
    FeatureDistance result;
    if (denominator <= kFeatureEpsilon * aa * bb) {
        // Parallel edges have no single closest pair.
        result.interior = false;
        result.distanceSquared = pointSegment(a0, b0, b1).distanceSquared;
        return result;
    }
    const float s = (ab * br - bb * ar) / denominator;
    const float t = (aa * br - ab * ar) / denominator;
    result.interior = s > 0.0f && s < 1.0f && t > 0.0f && t < 1.0f;
    result.distanceSquared = ((a0 + da * s) - (b0 + db * t)).lengthSquared3();
    return result;
}

FeatureDistance featureDistance(const GskManifold::CachePoint& point, const Vector4* vertices)
{
    auto v = [&](int k) { return vertices[point.vertices[k]]; };
    switch (point.dimA * 4 + point.dimB) {
    case 1 * 4 + 1: {
        FeatureDistance result;
        result.distanceSquared = (v(0) - v(1)).lengthSquared3();
        return result;
    }
    case 1 * 4 + 2: return pointSegment(v(0), v(1), v(2));
    case 2 * 4 + 1: return pointSegment(v(2), v(0), v(1));
    case 1 * 4 + 3: return pointTriangle(v(0), v(1), v(2), v(3));
    case 3 * 4 + 1: return pointTriangle(v(3), v(0), v(1), v(2));
    case 2 * 4 + 2: return segmentSegment(v(0), v(1), v(2), v(3));
    default: {
        FeatureDistance result;
        result.supported = false;
        return result;
    }
    }
}

} // namespace

// @func 0x009AC830 hkpGskManifold_verifyAndGetPoints
// NOTE: the console also re-projects interior points before keeping them; the port keeps
// every interior point within the distance limit.
bool verifyManifold(GskManifold& manifold, const Vector4* vertices, float maxDistanceSquared, int firstPoint,
                    ContactMgr& mgr, ConstraintOwner& owner)
{
    bool featureLost = false;
    bool remove[GskManifold::kMaxPoints] = {};
    for (int i = firstPoint; i < manifold.m_numContactPoints; ++i) {
        const FeatureDistance check = featureDistance(manifold.m_points[i], vertices);
        if (!check.supported || check.distanceSquared > maxDistanceSquared) {
            remove[i] = true;
        } else if (!check.interior) {
            remove[i] = true;
            featureLost = true;
        }
    }
    // From the back, so the point moved into a freed slot has already been checked.
    for (int i = manifold.m_numContactPoints - 1; i >= firstPoint; --i) {
        if (!remove[i])
            continue;
        const GskManifold::ContactPointId id = manifold.m_points[i].id;
        if (id != GskBaseAgentPoints::kPotentialId)
            mgr.removeContactPoint(id, owner);
        manifold.removePoint(i);
    }
    return featureLost;
}

namespace {

// Closest points of a manifold point's A part and B part (A space).
void featureClosestPoints(const GskManifold::CachePoint& point, const Vector4* vertices, Vector4& onA, Vector4& onB)
{
    auto v = [&](int k) { return vertices[point.vertices[k]]; };
    auto onSegment = [](const Vector4& p, const Vector4& a, const Vector4& b) {
        const Vector4 ab = b - a;
        const float lengthSquared = ab.lengthSquared3();
        float t = lengthSquared > 0.0f ? (p - a).dot3(ab) / lengthSquared : 0.0f;
        t = std::clamp(t, 0.0f, 1.0f);
        return a + ab * t;
    };
    auto onPlane = [](const Vector4& p, const Vector4& a, const Vector4& b, const Vector4& c) {
        const Vector4 n = (b - a).cross(c - a);
        const float nn = n.lengthSquared3();
        return nn > 0.0f ? p - n * (n.dot3(p - a) / nn) : a;
    };
    switch (point.dimA * 4 + point.dimB) {
    case 1 * 4 + 2: onA = v(0); onB = onSegment(onA, v(1), v(2)); return;
    case 2 * 4 + 1: onB = v(2); onA = onSegment(onB, v(0), v(1)); return;
    case 1 * 4 + 3: onA = v(0); onB = onPlane(onA, v(1), v(2), v(3)); return;
    case 3 * 4 + 1: onB = v(3); onA = onPlane(onB, v(0), v(1), v(2)); return;
    case 2 * 4 + 2: {
        const Vector4 a0 = v(0), da = v(1) - a0, b0 = v(2), db = v(3) - b0, r = a0 - b0;
        const float aa = da.dot3(da), ab = da.dot3(db), bb = db.dot3(db);
        const float denominator = aa * bb - ab * ab;
        if (denominator <= kFeatureEpsilon * aa * bb) {
            onA = a0;
            onB = onSegment(a0, b0, v(3));
            return;
        }
        const float sa = std::clamp((ab * db.dot3(r) - bb * da.dot3(r)) / denominator, 0.0f, 1.0f);
        const float tb = std::clamp((aa * db.dot3(r) - ab * da.dot3(r)) / denominator, 0.0f, 1.0f);
        onA = a0 + da * sa;
        onB = b0 + db * tb;
        return;
    }
    default:   // a single vertex on each side (a zombie keeps no feature; its slot is unused)
        onA = point.dimA ? v(0) : Vector4{};
        onB = point.dimB ? v(point.dimA) : onA;
        return;
    }
}

// The manifold's vertex list from position `at` on gets one more slot.
void insertVertexSlot(GskManifold& manifold, int at)
{
    const int numVertices = manifold.m_numVertsA + manifold.m_numVertsB;
    for (int v = numVertices; v > at; --v)
        manifold.m_vertices[v] = manifold.m_vertices[v - 1];
    for (int p = 0; p < manifold.m_numContactPoints; ++p) {
        GskManifold::CachePoint& point = manifold.m_points[p];
        for (int k = 0; k < point.dimA + point.dimB && k < 4; ++k) {
            if (point.vertices[k] >= at)
                ++point.vertices[k];
        }
    }
}

// Makes `feature` the manifold's point 0 (the slot must already be free), sharing
// vertices already in the list and adding the others (A's at the end of A's part, B's at
// the end of the list).
void storeAsFirstPoint(GskManifold& manifold, const GskFeatureCache& feature, GskManifold::ContactPointId id)
{
    GskManifold::CachePoint point;
    point.dimA = feature.dimA;
    point.dimB = feature.dimB;
    point.id = id;
    // Look the vertices up before the point is in place, so inserting slots does not
    // renumber its own references twice.
    for (int k = 0; k < feature.dimA; ++k) {
        int found = -1;
        for (int v = 0; v < manifold.m_numVertsA && found < 0; ++v)
            found = manifold.m_vertices[v] == feature.vertices[k] ? v : -1;
        if (found < 0) {
            found = manifold.m_numVertsA;
            insertVertexSlot(manifold, found);
            for (int j = 0; j < k; ++j) {   // earlier B-side references are not affected
                if (point.vertices[j] >= found)
                    ++point.vertices[j];
            }
            manifold.m_vertices[found] = feature.vertices[k];
            ++manifold.m_numVertsA;
        }
        point.vertices[k] = std::uint8_t(found);
    }
    for (int k = 0; k < feature.dimB; ++k) {
        const std::uint16_t id16 = feature.vertices[feature.dimA + k];
        const int begin = manifold.m_numVertsA;
        const int end = begin + manifold.m_numVertsB;
        int found = -1;
        for (int v = begin; v < end && found < 0; ++v)
            found = manifold.m_vertices[v] == id16 ? v : -1;
        if (found < 0) {
            found = end;
            manifold.m_vertices[found] = id16;
            ++manifold.m_numVertsB;
        }
        point.vertices[feature.dimA + k] = std::uint8_t(found);
    }
    manifold.m_points[0] = point;
}

// Inserts `feature` in front of the existing points.
void insertFirstPoint(GskManifold& manifold, const GskFeatureCache& feature, GskManifold::ContactPointId id)
{
    for (int i = manifold.m_numContactPoints; i > 0; --i)
        manifold.m_points[i] = manifold.m_points[i - 1];
    // Slot 0 is free while the vertices are merged: count it only afterwards.
    GskManifold::CachePoint saved = manifold.m_points[0];
    saved.dimA = saved.dimB = 0;
    manifold.m_points[0] = saved;
    ++manifold.m_numContactPoints;
    storeAsFirstPoint(manifold, feature, id);
}

// Drops the vertices only point 0 (about to be overwritten) uses.
void releaseFirstPointVertices(GskManifold& manifold)
{
    GskManifold::CachePoint& first = manifold.m_points[0];
    first.dimA = first.dimB = 0;
    bool used[GskManifold::kMaxVertices] = {};
    for (int p = 1; p < manifold.m_numContactPoints; ++p) {
        const GskManifold::CachePoint& point = manifold.m_points[p];
        for (int k = 0; k < point.dimA + point.dimB && k < 4; ++k)
            used[point.vertices[k]] = true;
    }
    const int numVertices = manifold.m_numVertsA + manifold.m_numVertsB;
    std::uint8_t remap[GskManifold::kMaxVertices + 1] = {};
    int kept = 0;
    for (int v = 0; v < numVertices; ++v) {
        remap[v] = std::uint8_t(kept);
        if (used[v])
            manifold.m_vertices[kept++] = manifold.m_vertices[v];
    }
    remap[numVertices] = std::uint8_t(kept);
    const int keptA = remap[manifold.m_numVertsA];
    manifold.m_numVertsA = std::uint8_t(keptA);
    manifold.m_numVertsB = std::uint8_t(kept - keptA);
    for (int p = 1; p < manifold.m_numContactPoints; ++p) {
        GskManifold::CachePoint& point = manifold.m_points[p];
        for (int k = 0; k < point.dimA + point.dimB && k < 4; ++k)
            point.vertices[k] = remap[point.vertices[k]];
    }
}

// Which of the five points (four kept, new one at 4) a full manifold drops: the four that
// span the most are kept, built greedily (farthest from the new point, farthest from that,
// largest triangle, farthest from the third). A new point left out still wins a slot when
// it is clearly deeper than its nearest neighbour: it then replaces the old point whose
// depth differs most relative to its distance. Returns 4 when the new point is dropped.
int pointToDrop(const ProcessCdPoint* points)
{
    auto position = [&](int i) { return points[i].contact.position; };
    auto depth = [&](int i) { return points[i].contact.separatingNormal.w; };
    const Vector4 newPosition = position(4);

    float toNew[4];
    int farthest = 0, nearest = 0;
    for (int i = 0; i < 4; ++i) {
        toNew[i] = (newPosition - position(i)).lengthSquared3();
        if (toNew[i] > toNew[farthest])
            farthest = i;
        if (toNew[i] < toNew[nearest])
            nearest = i;
    }

    bool used[5] = {};
    const int first = farthest;
    used[first] = true;

    // The new point is favoured as the second point unless another is 5% farther.
    constexpr float kNewPointBias = 1.05f;
    int second = 4;
    float best = toNew[first] * kNewPointBias;
    for (int i = 0; i < 4; ++i) {
        const float d = (position(i) - position(first)).lengthSquared3();
        if (!used[i] && d > best) {
            best = d;
            second = i;
        }
    }
    used[second] = true;

    const Vector4 edge = position(first) - position(second);
    int third = -1;
    best = 0.0f;
    for (int i = 0; i < 5; ++i) {
        if (used[i])
            continue;
        const float area = edge.cross(position(i) - position(first)).lengthSquared3();
        if (third < 0 || area > best) {
            best = area;
            third = i;
        }
    }
    used[third] = true;

    int fourth = -1;
    best = 0.0f;
    for (int i = 0; i < 5; ++i) {
        if (used[i])
            continue;
        const float d = (position(i) - position(third)).lengthSquared3();
        if (fourth < 0 || d > best) {
            best = d;
            fourth = i;
        }
    }
    used[fourth] = true;

    if (!used[4]) {
        // The area choice left the new point out; keep it anyway if it is much deeper.
        constexpr float kDeeperFactor = 526.0f;
        const float deeper = depth(4) - depth(nearest);
        if (deeper < 0.0f && deeper * deeper * kDeeperFactor > toNew[nearest]) {
            constexpr float kMinRatio = 0.0305f;
            constexpr float kEpsilon = 1e-9f;
            int drop = 4;
            float ratio = kMinRatio;
            for (int i = 0; i < 4; ++i) {
                const float dz = depth(i) - depth(4);
                const float score = dz * dz + kEpsilon;
                if (ratio * toNew[i] < score) {
                    ratio = score / (toNew[i] + kEpsilon);
                    drop = i;
                }
            }
            return drop;
        }
        return 4;
    }
    for (int i = 0; i < 4; ++i) {
        if (!used[i])
            return i;
    }
    return 4;
}

} // namespace

// @func 0x009AB5A0 hkpGskManifold_addPoint
int addManifoldPoint(GskManifold& manifold, const CdBody& bodyA, const CdBody& bodyB,
                     const ProcessCollisionInput& input, ProcessCollisionOutput& output,
                     const GskFeatureCache& feature, ProcessCdPoint& newPoint, ProcessCdPoint* contactPoints,
                     ContactMgr& mgr, bool allowPotential)
{
    constexpr GskManifold::ContactPointId kPotential = GskBaseAgentPoints::kPotentialId;
    constexpr int kFaceOfB = 3;

    if (manifold.m_numContactPoints < GskManifold::kMaxPoints) {
        GskManifold::ContactPointId id = kPotential;
        if (!allowPotential || feature.dimB == kFaceOfB) {
            id = mgr.addContactPoint(bodyA, bodyB, input, output, &feature, newPoint.contact);
            if (id == kPotential)
                return kManifoldPointRejected;
        }
        newPoint.contactPointId = id;
        insertFirstPoint(manifold, feature, id);
        return kManifoldPointAdded;
    }

    const int drop = pointToDrop(contactPoints);
    if (drop == 4)
        return kManifoldPointRejected;

    // The dropped point's slot takes point 0, whose slot then takes the new feature.
    ConstraintOwner& owner = *output.constraintOwner;
    // NOTE: the console hands the id back unconditionally; a waiting (potential) point has
    // none to give back.
    if (manifold.m_points[drop].id != kPotential)
        mgr.removeContactPoint(manifold.m_points[drop].id, owner);
    if (drop != 0)
        manifold.m_points[drop] = manifold.m_points[0];
    releaseFirstPointVertices(manifold);

    const GskManifold::ContactPointId id =
        mgr.addContactPoint(bodyA, bodyB, input, output, &feature, newPoint.contact);
    if (id == kPotential) {
        // The new point cannot be kept: the last point fills the hole.
        const int last = manifold.m_numContactPoints - 1;
        manifold.m_points[0] = manifold.m_points[last];
        manifold.m_numContactPoints = std::uint8_t(last);
        contactPoints[drop] = contactPoints[3];
        return kManifoldPointLost;
    }
    newPoint.contactPointId = id;
    contactPoints[drop] = newPoint;
    storeAsFirstPoint(manifold, feature, id);
    return drop;
}

void writeManifoldContactPoints(const GskManifold& manifold, int firstPoint, const Vector4* vertices,
                                const Vector4& normal, float radiusA, float radiusB, const Transform& transformA,
                                ProcessCdPoint* out)
{
    const Vector4 worldNormal = transformA.rotation.multiply(normal);
    for (int i = firstPoint; i < manifold.m_numContactPoints; ++i) {
        const GskManifold::CachePoint& point = manifold.m_points[i];
        Vector4 onA, onB;
        featureClosestPoints(point, vertices, onA, onB);
        ProcessCdPoint& cd = *out++;
        cd.contact.position = transformedPos(transformA, onB + normal * radiusB);
        cd.contact.position.w = 0.0f;
        cd.contact.separatingNormal = worldNormal;
        cd.contact.separatingNormal.w = (onA - onB).dot3(normal) - (radiusA + radiusB);
        cd.contactPointId = point.id;
    }
}

// @func 0x009AB4B0 hkpGskManifold_cleanup
void releaseManifoldPoints(GskManifold& manifold, ContactMgr& mgr, ConstraintOwner& owner)
{
    for (int i = 0; i < manifold.m_numContactPoints; ++i) {
        const GskManifold::ContactPointId id = manifold.m_points[i].id;
        if (id != GskBaseAgentPoints::kPotentialId)
            mgr.removeContactPoint(id, owner);
    }
    manifold.m_numVertsA = 0;
    manifold.m_numVertsB = 0;
    manifold.m_numContactPoints = 0;
}

} // namespace hk

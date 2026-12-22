// Expanding convex polytope helpers; see hkConvexPolytope.h.
#include "middleware/havok/hkConvexPolytope.h"

#include <cfloat>
#include <cmath>

#include "middleware/havok/hkTriangleUtil.h"

namespace hk {

void ConvexPolytope::clearMarks()
{
    for (int i = 0; i < numFaces; ++i)
        faces[i].state = kFaceFresh;
    for (int i = 0; i < numVertices; ++i)
        vertices[i].horizonEdge = nullptr;
}

// @func 0x008FCAD0 hkpConvexPolytope::updatePlane
void ConvexPolytope::updatePlane(Face& face)
{
    const Vector4& p0 = face.edges[0].vertex->position;
    const Vector4& p1 = face.edges[1].vertex->position;
    const Vector4& p2 = face.edges[2].vertex->position;
    Vector4 n = (p0 - p1).cross(p1 - p2);
    const float lenSq = n.dot3(n);
    n = lenSq > 0.0f ? n * (1.0f / std::sqrt(lenSq)) : Vector4{0.0f, 0.0f, 0.0f, 0.0f};
    face.normal = n;
    face.distance = p0.dot3(n);
}

// @func 0x008FDA38 hkpConvexPolytope::initTetrahedron
void ConvexPolytope::initTetrahedron()
{
    struct EdgeLink {
        int vertex;
        int twinFace;
        int twinEdge;
    };
    static constexpr EdgeLink kLinks[4][3] = {
        {{0, 2, 2}, {2, 3, 0}, {1, 1, 0}},
        {{0, 0, 2}, {1, 3, 2}, {3, 2, 0}},
        {{0, 1, 2}, {3, 3, 1}, {2, 0, 0}},
        {{1, 0, 1}, {2, 2, 1}, {3, 1, 1}},
    };

    // Orientation check on triangle (1, 2, 3) before linking.
    Face probe;
    probe.edges[0].vertex = &vertices[1];
    probe.edges[1].vertex = &vertices[2];
    probe.edges[2].vertex = &vertices[3];
    updatePlane(probe);
    const bool swap =
        !std::signbit((vertices[0].position - vertices[1].position).dot3(probe.normal));

    numFaces = 4;
    for (int f = 0; f < 4; ++f) {
        Face& face = faces[f];
        face.state = kFaceFresh;
        for (int e = 0; e < 3; ++e) {
            Edge& edge = face.edges[e];
            int v = kLinks[f][e].vertex;
            if (swap && v < 2)
                v ^= 1;
            edge.vertex = &vertices[v];
            edge.next = &face.edges[(e + 1) % 3];
            edge.twin = &faces[kLinks[f][e].twinFace].edges[kLinks[f][e].twinEdge];
            edge.face = &face;
        }
    }
    for (int f = 0; f < 4; ++f)
        updatePlane(faces[f]);
}

// @func 0x008FC7B0 hkpConvexPolytope::walkToOriginFace
ConvexPolytope::Face* ConvexPolytope::walkToOriginFace(Face* start)
{
    // Signed tolerance on (origin side of edge)^2 relative to the edge length^2.
    constexpr float kOutsideTolerance = -1e-10f;
    constexpr float kCloserPlaneRatio = 0.9f;

    clearMarks();

    Face* face = start;
    const Edge* cameFrom = nullptr;
    for (;;) {
        face->state = kFaceVisited;

        Face* nextFace = nullptr;
        const Edge* crossed = nullptr;
        for (Edge& edge : face->edges) {
            if (edge.twin == cameFrom && cameFrom != nullptr)
                continue;   // don't walk straight back

            const Vector4& from = edge.vertex->position;
            const Vector4 dir = edge.next->vertex->position - from;
            // Positive when the origin lies on the inner side of this edge.
            const float side = from.dot3(dir.cross(face->normal));
            if (!(kOutsideTolerance * dir.dot3(dir) > side * std::fabs(side)))
                continue;

            Face* neighbour = edge.twin->face;
            if (start->distance > 0.0f &&
                neighbour->distance < start->distance * kCloserPlaneRatio)
                continue;

            nextFace = neighbour;
            crossed = &edge;
            break;
        }

        if (!nextFace)
            return face;
        if (nextFace->state == kFaceVisited)
            return nextFace;
        cameFrom = crossed;
        face = nextFace;
    }
}

// @func 0x008FCE78 hkpConvexPolytope::findHorizon
ConvexPolytope::ExpandResult ConvexPolytope::findHorizon(Face* visibleFace,
                                                         const Vector4& point,
                                                         int& horizonCount,
                                                         Edge*& lastHorizonEdge)
{
    constexpr float kToleranceStep = 1e-7f;   // 0x33D6BF95

    ExpandResult result = kExpandOk;
    for (Edge& edge : visibleFace->edges) {
        Edge* twin = edge.twin;
        Face* neighbour = twin->face;

        if (neighbour->state == kFaceFresh) {
            const float d = neighbour->normal.dot3(point - neighbour->edges[0].vertex->position);
            FaceState state;
            if (d > planeTolerance) {
                state = kFaceVisible;
                if (d < minVisibleDistance)
                    minVisibleDistance = d;
            } else {
                // Hidden; a face just under the tolerance pushes the tolerance up so it
                // stays clearly hidden.
                if (planeTolerance < d + kToleranceStep)
                    planeTolerance = d + kToleranceStep;
                state = kFaceHidden;
            }
            if (planeTolerance >= minVisibleDistance) {
                neighbour->state = kFaceAbort;
                result = kExpandFailed;
                break;
            }
            neighbour->state = state;
            if (state == kFaceVisible) {
                if (findHorizon(neighbour, point, horizonCount, lastHorizonEdge) ==
                    kExpandFailed) {
                    result = kExpandFailed;
                    break;
                }
                continue;
            }
        }

        if (neighbour->state == kFaceHidden) {
            twin->vertex->horizonEdge = twin;
            ++horizonCount;
            lastHorizonEdge = twin;
        }
    }

    visibleFace->distance = FLT_MAX;
    if (numRemovedFaces >= kMaxRemovedFaces)
        return kExpandFailed;
    removedFaces[numRemovedFaces++] = visibleFace;
    return result;
}

// @func 0x008FCB98 hkpConvexPolytope::findClosestPlanePair
void findClosestPlanePair(const ConvexPolytope& a, const ConvexPolytope& b,
                          Vector4& separatingPlane, const ConvexPolytope::Face*& faceA,
                          const ConvexPolytope::Face*& faceB)
{
    constexpr float kMinCos = -0.5f;
    constexpr float kDegenerate = 1.1920929e-07f; // 0x34000000

    float best = FLT_MAX;
    float weightA = 0.0f;
    float weightB = 0.0f;

    // Both pools are scanned from the last triangle down (b's first triangle is skipped,
    // as on the console).
    for (int i = a.numFaces - 1; i >= 0; --i) {
        const ConvexPolytope::Face& fa = a.faces[i];
        const float dA = fa.distance;
        if (dA * dA > best)
            continue;
        for (int j = b.numFaces - 1; j > 0; --j) {
            const ConvexPolytope::Face& fb = b.faces[j];
            const float dB = fb.distance;
            if (dB * dB > best)
                continue;
            const float c = fa.normal.dot3(fb.normal);
            if (kMinCos > c)
                continue;

            // Point x = s*nA + t*nB on both planes nearest to the origin, with the
            // degenerate cases falling back to the single nearer plane.
            const float eA = dA - c * dB;
            const float eB = dB - c * dA;
            float sA, sB, distSq;
            if (eA <= kDegenerate) {
                if (dA > kDegenerate) {
                    sA = 0.0f; sB = 1.0f; distSq = dB * dB;
                } else {
                    sA = sB = 0.5f; distSq = -c * c;
                }
            } else if (eB <= kDegenerate) {
                if (dB > kDegenerate) {
                    sA = 1.0f; sB = 0.0f; distSq = dA * dA;
                } else {
                    sA = sB = 0.5f; distSq = -c * c;
                }
            } else {
                float coefA, coefB;   // x = coefA*nA + coefB*nB
                if (eA > eB) {
                    const float r = eB / eA;
                    const float k = 1.0f + c * r;
                    sA = 1.0f / k;  sB = r * sA;
                    coefA = dA / k; coefB = r * coefA;
                } else {
                    const float r = eA / eB;
                    const float k = 1.0f + c * r;
                    sB = 1.0f / k;  sA = r * sB;
                    coefB = dB / k; coefA = r * coefB;
                }
                const float along = coefA + coefB * c;
                distSq = along * along + coefB * coefB * (1.0f - c * c);
            }
            if (distSq >= best)
                continue;
            best = distSq;
            weightA = sA;
            weightB = sB;
            faceA = &fa;
            faceB = &fb;
        }
    }

    Vector4 dir{0.0f, 0.0f, 0.0f, 0.0f};
    if (best < FLT_MAX && faceA && faceB)
        dir = faceA->normal * weightA + faceB->normal * weightB;
    const float lenSq = dir.dot3(dir);
    if (lenSq > 0.0f)
        dir = dir * (1.0f / std::sqrt(lenSq));
    dir.w = std::sqrt(best > 0.0f && best < FLT_MAX ? best : 0.0f);
    separatingPlane = dir;
}

// The smallest height at which faces can be told apart into those `point` lies in front of and the others:
// no face is just above it. Without this, points nearly in the plane of a face (the sides of boxes and
// cylinders bring many) would leave the horizon search undecided.
float ConvexPolytope::separatingTolerance(const Vector4& point) const
{
    constexpr float kMargin = 2e-7f;   // twice what findHorizon keeps between the two kinds
    float tolerance = 0.0f;
    for (bool raised = true; raised;) {
        raised = false;
        for (int i = 0; i < numFaces; ++i) {
            const Face& face = faces[i];
            if (face.distance == FLT_MAX)
                continue;
            const float d = face.normal.dot3(point - face.edges[0].vertex->position);
            if (d > tolerance && d <= tolerance + kMargin) {
                tolerance = d;
                raised = true;
            }
        }
    }
    return tolerance;
}

ConvexPolytope::ExpandResult ConvexPolytope::addVertex(Face* visibleFace, const Vertex& point)
{
    if (numVertices >= kMaxVertices)
        return kExpandFailed;

    clearMarks();
    planeTolerance = separatingTolerance(point.position);
    minVisibleDistance = FLT_MAX;
    visibleFace->state = kFaceVisible;
    int horizonCount = 0;
    Edge* horizon = nullptr;
    if (findHorizon(visibleFace, point.position, horizonCount, horizon) == kExpandFailed ||
        !horizon || horizonCount < 3)
        return kExpandFailed;

    Vertex* apex = &vertices[numVertices++];
    *apex = point;
    apex->horizonEdge = nullptr;

    // Walk the horizon loop. Each horizon half-edge h (in a surviving face, from a to b)
    // gets the new triangle (b, a, apex); consecutive triangles share their apex edges.
    Face* first = nullptr;
    Face* previous = nullptr;
    Edge* h = horizon;
    for (int i = 0; i < horizonCount; ++i) {
        Face* face;
        if (numRemovedFaces > 0) {
            face = removedFaces[--numRemovedFaces];
        } else if (numFaces < kMaxFaces) {
            face = &faces[numFaces++];
        } else {
            return kExpandFailed;
        }
        Vertex* a = h->vertex;
        Vertex* b = h->next->vertex;
        face->state = kFaceFresh;
        face->edges[0] = {b, &face->edges[1], h, face};
        face->edges[1] = {a, &face->edges[2], nullptr, face};
        face->edges[2] = {apex, &face->edges[0], nullptr, face};
        h->twin = &face->edges[0];
        updatePlane(*face);

        // The previous triangle's (apex -> a') edge pairs with this one's (a -> apex)
        // when the loop runs b' == a; the loop is followed through the successor link.
        if (previous) {
            previous->edges[1].twin = &face->edges[2];
            face->edges[2].twin = &previous->edges[1];
        } else {
            first = face;
        }
        previous = face;

        a->horizonEdge = nullptr;
        // Successor: the horizon edge that ends where this one starts.
        Edge* next = nullptr;
        for (Vertex* v = vertices; v != apex; ++v) {
            if (v->horizonEdge && v->horizonEdge->next->vertex == a) {
                next = v->horizonEdge;
                break;
            }
        }
        if (!next) {
            if (i + 1 != horizonCount)
                return kExpandFailed;
            break;
        }
        h = next;
    }
    if (!first || previous == first)
        return kExpandFailed;
    previous->edges[1].twin = &first->edges[2];
    first->edges[2].twin = &previous->edges[1];
    return kExpandOk;
}

// @func 0x008FDEC0 hkpConvexPolytope::setSupportVertex
void setSupportVertex(const MinkowskiSupport& support, const Vector4& direction,
                      ConvexPolytope::Vertex& vertex)
{
    Vector4 bInA;
    support.getSupport(direction, vertex.pointA, vertex.pointB, bInA);
    vertex.position = vertex.pointA - bInA;
    vertex.position.w = 0.0f;
}

// @func 0x008FDF78 hkpConvexPolytope::setExtremeSupportVertex
float setExtremeSupportVertex(const MinkowskiSupport& support, const Vector4& direction,
                              const Vector4& point, ConvexPolytope::Vertex& vertex)
{
    ConvexPolytope::Vertex forward;
    setSupportVertex(support, direction, forward);
    const Vector4 back = direction * -1.0f;
    setSupportVertex(support, back, vertex);
    const float forwardDistance = direction.dot3(forward.position - point);
    const float backDistance = back.dot3(vertex.position - point);
    if (forwardDistance > backDistance) {
        vertex = forward;
        return forwardDistance;
    }
    return backDistance;
}

namespace {

// Any unit vector perpendicular to `v`.
Vector4 perpendicular(const Vector4& v)
{
    const Vector4 axis = std::fabs(v.x) < std::fabs(v.y)
                             ? (std::fabs(v.x) < std::fabs(v.z) ? Vector4{1, 0, 0, 0} : Vector4{0, 0, 1, 0})
                             : (std::fabs(v.y) < std::fabs(v.z) ? Vector4{0, 1, 0, 0} : Vector4{0, 0, 1, 0});
    Vector4 p = v.cross(axis);
    const float lenSq = p.dot3(p);
    return lenSq > 0.0f ? p * (1.0f / std::sqrt(lenSq)) : Vector4{1, 0, 0, 0};
}

bool spansVolume(const ConvexPolytope::Vertex* v)
{
    const Vector4 e1 = v[1].position - v[0].position;
    const Vector4 e2 = v[2].position - v[0].position;
    const Vector4 e3 = v[3].position - v[0].position;
    return std::fabs(e1.cross(e2).dot3(e3)) > 1e-12f;
}

// Grows the start simplex to four vertices spanning a volume.
bool buildTetrahedron(const MinkowskiSupport& support, ConvexPolytope::Vertex* v, int count)
{
    constexpr float kMinGain = 1e-6f;
    static const Vector4 kAxes[3] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};

    // Keep only start points that add a dimension: an edge-edge feature, for example, gives
    // four points of one plane.
    int kept = 1;
    for (int i = 1; i < count && kept < 4; ++i) {
        const Vector4 e = v[i].position - v[0].position;
        bool adds;
        if (kept == 1) {
            adds = e.dot3(e) > kMinGain * kMinGain;
        } else if (kept == 2) {
            const Vector4 d = v[1].position - v[0].position, c = d.cross(e);
            adds = c.dot3(c) > 1e-6f * d.dot3(d) * e.dot3(e);
        } else {
            const Vector4 n = (v[1].position - v[0].position).cross(v[2].position - v[0].position);
            const float h = n.dot3(e);
            adds = h * h > 1e-6f * n.dot3(n) * e.dot3(e);
        }
        if (adds)
            v[kept++] = v[i];
    }
    count = kept;

    if (count < 2) {
        // A point: the extreme support along the first axis that moves away from it.
        for (const Vector4& axis : kAxes) {
            if (setExtremeSupportVertex(support, axis, v[0].position, v[1]) > kMinGain) {
                count = 2;
                break;
            }
        }
        if (count < 2)
            return false;
    }
    if (count < 3) {
        // A segment: search perpendicular to it, rotating the search direction around it.
        const Vector4 dir = v[1].position - v[0].position;
        const Vector4 p0 = perpendicular(dir);
        const Vector4 p1 = dir.cross(p0) * (1.0f / std::sqrt(dir.dot3(dir)));
        if (setExtremeSupportVertex(support, p0, v[0].position, v[2]) <= kMinGain &&
            setExtremeSupportVertex(support, p1, v[0].position, v[2]) <= kMinGain)
            return false;
        count = 3;
    }
    if (count < 4) {
        // A triangle: the extreme support along its normal.
        Vector4 n = (v[1].position - v[0].position).cross(v[2].position - v[0].position);
        const float lenSq = n.dot3(n);
        if (!(lenSq > 0.0f))
            return false;
        n = n * (1.0f / std::sqrt(lenSq));
        if (setExtremeSupportVertex(support, n, v[0].position, v[3]) <= kMinGain)
            return false;
    }
    return spansVolume(v);
}

} // namespace

// @func 0x008F7418 hkpConvexPolytope::solvePenetration
// NOTE: the console's driver interleaves the simplex growth, a degenerate-simplex fallback
// and the walk-based search for the face nearest the origin (walkToOriginFace) in one
// 8.5 KB routine; the port grows the simplex up front and picks the nearest live face by
// a scan, which finds the same face on a convex polytope around the origin.
bool solvePenetration(const MinkowskiSupport& support, const ConvexPolytope::Vertex* start,
                      int numStart, float epsilon, ConvexPolytope& polytope,
                      PenetrationResult& result)
{
    constexpr int kMaxIterations = 64;

    result = PenetrationResult{};
    polytope.numVertices = 0;
    polytope.numFaces = 0;
    polytope.numRemovedFaces = 0;
    polytope.planeTolerance = 0.0f;
    polytope.minVisibleDistance = FLT_MAX;

    ConvexPolytope::Vertex* v = polytope.vertices;
    numStart = numStart < 0 ? 0 : (numStart > 4 ? 4 : numStart);
    for (int i = 0; i < numStart; ++i)
        v[i] = start[i];
    if (numStart == 0)
        setSupportVertex(support, Vector4{1, 0, 0, 0}, v[numStart++]);
    if (!buildTetrahedron(support, v, numStart))
        return false;
    polytope.numVertices = 4;
    polytope.initTetrahedron();

    ConvexPolytope::Face* best = nullptr;
    ConvexPolytope::Face failedFace;
    bool converged = false;
    for (int iteration = 0; iteration < kMaxIterations; ++iteration) {
        best = nullptr;
        for (int i = 0; i < polytope.numFaces; ++i) {
            ConvexPolytope::Face& face = polytope.faces[i];
            if (face.distance != FLT_MAX && (!best || face.distance < best->distance))
                best = &face;
        }
        if (!best)
            return false;

        ConvexPolytope::Vertex next;
        setSupportVertex(support, best->normal, next);
        if (next.position.dot3(best->normal) - best->distance <= epsilon) {
            converged = true;
            break;
        }
        // A failed expansion may have retired or reused this face: stop at a copy.
        const ConvexPolytope::Face bestCopy = *best;
        if (polytope.addVertex(best, next) == ConvexPolytope::kExpandFailed) {
            failedFace = bestCopy;
            best = &failedFace;
            break;
        }
    }

    result.converged = converged;
    result.normal = best->normal;
    result.depth = best->distance;
    for (int k = 0; k < 3; ++k)
        result.face[k] = best->edges[k].vertex;
    result.weights = TriangleUtil::calcBarycentricCoordinates(
        best->normal * best->distance, result.face[0]->position, result.face[1]->position,
        result.face[2]->position);
    return true;
}

namespace {

// True when `point` is strictly inside the polytope (behind every live face).
bool isInside(const ConvexPolytope& p, const Vector4& point, float tolerance)
{
    for (int i = 0; i < p.numFaces; ++i) {
        const ConvexPolytope::Face& f = p.faces[i];
        if (f.distance != FLT_MAX && f.normal.dot3(point) - f.distance > -tolerance)
            return false;
    }
    return true;
}

bool isInsideAnyOther(const ConvexPolytope* polytopes, int count, int self, const Vector4& point,
                      float tolerance)
{
    for (int j = 0; j < count; ++j)
        if (j != self && isInside(polytopes[j], point, tolerance))
            return true;
    return false;
}

bool projectsInsideFace(const ConvexPolytope::Face& f, Vector4& weights)
{
    weights = TriangleUtil::calcBarycentricCoordinates(
        f.normal * f.distance, f.edges[0].vertex->position, f.edges[1].vertex->position,
        f.edges[2].vertex->position);
    constexpr float kSlack = -1e-4f;
    return weights.x >= kSlack && weights.y >= kSlack && weights.z >= kSlack;
}

// Pushes the polytope out along `face` if the shape reaches further; false when the face
// already lies on the true surface (or the polytope cannot grow any more).
bool expandAlong(const MinkowskiSupport& support, ConvexPolytope& p, ConvexPolytope::Face* face,
                 float epsilon)
{
    ConvexPolytope::Vertex next;
    setSupportVertex(support, face->normal, next);
    if (next.position.dot3(face->normal) - face->distance <= epsilon)
        return false;
    return p.addVertex(face, next) == ConvexPolytope::kExpandOk;
}

} // namespace

// @func 0x009AD5D0 hkpGskUtil::solveUnionPenetration
// NOTE: the console takes shape A, the child shapes, their GSK caches and the B-to-A
// transform and builds one 0x3090-byte polytope context per child in LIFO memory
// (children beyond two are ignored); afterwards it writes each child's final face back as
// its GSK simplex. The port takes Minkowski support adapters and start simplices and
// returns the faces; the search (single-face candidates outside the other polytopes,
// plane-pair candidates, growth along the winning faces) is a fresh implementation.
bool solveUnionPenetration(const MinkowskiSupport* const* supports,
                           const ConvexPolytope::Vertex* const* starts, const int* numStarts,
                           int numChildren, float epsilon, ConvexPolytope* polytopes,
                           UnionPenetrationResult& result)
{
    constexpr int kMaxIterations = 64;
    result = UnionPenetrationResult{};
    const int n = numChildren < UnionPenetrationResult::kMaxChildren
                      ? numChildren : UnionPenetrationResult::kMaxChildren;
    if (n <= 0)
        return false;
    result.numChildren = n;

    for (int c = 0; c < n; ++c) {
        ConvexPolytope& p = polytopes[c];
        p.numVertices = p.numFaces = p.numRemovedFaces = 0;
        p.planeTolerance = 0.0f;
        p.minVisibleDistance = FLT_MAX;
        int count = numStarts[c] < 0 ? 0 : (numStarts[c] > 4 ? 4 : numStarts[c]);
        for (int i = 0; i < count; ++i)
            p.vertices[i] = starts[c][i];
        if (count == 0)
            setSupportVertex(*supports[c], Vector4{1, 0, 0, 0}, p.vertices[count++]);
        if (!buildTetrahedron(*supports[c], p.vertices, count))
            return false;
        p.numVertices = 4;
        p.initTetrahedron();
    }

    ConvexPolytope::Face* bestFace[UnionPenetrationResult::kMaxChildren] = {};
    Vector4 bestPoint;
    for (int iteration = 0; iteration < kMaxIterations; ++iteration) {
        float bestDistance = FLT_MAX;
        for (int c = 0; c < n; ++c)
            bestFace[c] = nullptr;

        // Escape points on a single child's surface.
        for (int c = 0; c < n; ++c) {
            ConvexPolytope& p = polytopes[c];
            for (int i = 0; i < p.numFaces; ++i) {
                ConvexPolytope::Face& f = p.faces[i];
                if (f.distance == FLT_MAX || f.distance >= bestDistance)
                    continue;
                Vector4 w;
                const Vector4 point = f.normal * f.distance;
                if (!projectsInsideFace(f, w) || isInsideAnyOther(polytopes, n, c, point, epsilon))
                    continue;
                bestDistance = f.distance;
                bestPoint = point;
                for (int k = 0; k < n; ++k)
                    bestFace[k] = k == c ? &f : nullptr;
            }
        }
        // Escape points where a face plane of each child meets.
        if (n == 2) {
            Vector4 plane;
            const ConvexPolytope::Face* fa = nullptr;
            const ConvexPolytope::Face* fb = nullptr;
            findClosestPlanePair(polytopes[0], polytopes[1], plane, fa, fb);
            if (fa && fb && plane.w < bestDistance) {
                bestDistance = plane.w;
                bestPoint = Vector4{plane.x, plane.y, plane.z, 0.0f} * plane.w;
                bestFace[0] = const_cast<ConvexPolytope::Face*>(fa);
                bestFace[1] = const_cast<ConvexPolytope::Face*>(fb);
            }
        }
        if (bestDistance == FLT_MAX)
            return false;

        bool grew = false;
        for (int c = 0; c < n; ++c)
            if (bestFace[c] && expandAlong(*supports[c], polytopes[c], bestFace[c], epsilon)) {
                grew = true;
                break;  // faces of that polytope may have moved: search again
            }
        if (!grew) {
            result.converged = true;
            break;
        }
    }

    // The faces are only reported when the last search grew nothing (a growth step may have
    // retired or reused them).
    const float len = std::sqrt(bestPoint.lengthSquared3());
    result.depth = len;
    result.normal = len > 0.0f ? bestPoint * (1.0f / len) : Vector4{0, 0, 1, 0};
    for (int c = 0; c < n; ++c) {
        if (!result.converged || !bestFace[c])
            continue;
        const ConvexPolytope::Face& f = *bestFace[c];
        result.face[c] = &f;
        result.weights[c] = TriangleUtil::calcBarycentricCoordinates(
            bestPoint, f.edges[0].vertex->position, f.edges[1].vertex->position,
            f.edges[2].vertex->position);
    }
    return result.converged;
}

} // namespace hk

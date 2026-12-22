// The expanding convex polytope used by Havok's penetration solver (EPA, 0x009AF638 /
// 0x008F7418) and by the 1n-machine contact welding pass (0x009AD5D0). The console keeps
// it as one fixed 0x3090-byte record: a vertex pool (0x40-byte records from +0x80, count
// at +0x20) and a triangle pool (0x50-byte records from +0xFA0, count at +0x40). Each
// triangle stores its outward unit normal, its plane distance from the origin and three
// half-edges that link to the neighbouring triangles. The port keeps the same pools with
// native pointers.
#pragma once

#include <cstdint>

#include "middleware/havok/hkMath.h"

namespace hk {

struct ConvexPolytope {
    static constexpr int kMaxVertices = 55;   // (0xE10 - 0x50) / 0x40
    static constexpr int kMaxRemovedFaces = 100;
    static constexpr int kMaxFaces = 106;     // (0x3090 - 0xFA0) / 0x50

    struct Face;
    struct Edge;

    struct Vertex {
        Vector4 position;   // pointA - pointB (in A's space)
        Vector4 pointA;     // +0x10: A's support vertex (A space, w = vertex id)
        Vector4 pointB;     // +0x20: B's support vertex (B space, w = vertex id). NOTE: the
                            // console keeps B's point in A space here with B's id in w.
        // Horizon half-edge that starts at this vertex during an expansion (console +0x30);
        // cleared by the walks.
        Edge* horizonEdge = nullptr;
    };

    // Half-edge: runs from `vertex` to `next->vertex`; `twin` is the opposite half-edge
    // owned by the neighbouring triangle.
    struct Edge {
        Vertex* vertex = nullptr;
        Edge* next = nullptr;
        Edge* twin = nullptr;
        Face* face = nullptr;
    };

    enum FaceState : std::int32_t {
        kFaceFresh = 0,
        kFaceVisible = 1,   // the new point lies in front of it: to be removed
        kFaceHidden = 2,    // stays; edges towards visible faces form the horizon
        kFaceVisited = 3,   // walkToOriginFace marker
        kFaceAbort = 4,     // expansion gave up at this face
    };

    enum ExpandResult : int { kExpandOk = 0, kExpandFailed = 2 };

    struct Face {
        Vector4 normal;          // outward unit normal
        Edge edges[3];
        float distance = 0.0f;   // plane distance from the origin (normal . vertex)
        std::int32_t state = kFaceFresh;
    };

    float planeTolerance = 0.0f;       // +0x00: a face counts as visible above this
    float minVisibleDistance = 0.0f;   // +0x10: smallest visible-face distance seen
    int numVertices = 0;               // +0x20
    int numRemovedFaces = 0;           // +0x30
    int numFaces = 0;                  // +0x40
    Vertex vertices[kMaxVertices];     // +0x50
    Face* removedFaces[kMaxRemovedFaces]; // +0xE10
    Face faces[kMaxFaces];             // +0xFA0

    void clearMarks();

    // Adds `point` (already known to see `visibleFace`) as a new vertex: finds the horizon
    // and replaces the visible faces by a fan of triangles from the horizon to the new
    // vertex, reusing retired face slots first. kExpandFailed when the horizon is
    // ambiguous or a pool is full (the polytope is then unusable for further expansion).
    ExpandResult addVertex(Face* visibleFace, const Vertex& point);

    // Builds the four triangles of a tetrahedron over vertices[0..3] (already filled in by
    // the caller): half-edge links, twins from a fixed table, outward normals and plane
    // distances. If vertex 0 lies on the outer side of the triangle (1, 2, 3) the roles of
    // vertices 0 and 1 are exchanged so every normal points away from the interior.
    void initTetrahedron();

    // Recomputes a triangle's unit normal and plane distance from its vertices.
    static void updatePlane(Face& face);

    // Starting at `start`, walks across neighbouring triangles towards the one whose
    // triangle contains the projection of the origin along its normal. An edge is crossed
    // only when the origin lies outside it and the neighbour's plane is not much closer
    // than the start plane would allow (90% rule while the start distance is positive).
    // Returns the triangle where the walk stopped (first already visited triangle, or one
    // with no edge to cross).
    Face* walkToOriginFace(Face* start);

    float separatingTolerance(const Vector4& point) const;

    // Horizon search for adding `point`: `visibleFace` (already classified visible) is
    // retired (distance FLT_MAX, appended to removedFaces) after its unvisited neighbours
    // are classified against `point` and the visible ones processed recursively. Every
    // edge leading into a hidden face is a horizon edge: its twin is linked from the twin's
    // start vertex, counted in `horizonCount` and remembered in `lastHorizonEdge`.
    // Fails when the classification becomes ambiguous (planeTolerance reaches
    // minVisibleDistance) or the removed-face list is full.
    ExpandResult findHorizon(Face* visibleFace, const Vector4& point, int& horizonCount,
                             Edge*& lastHorizonEdge);
};

// Supplies points of the Minkowski difference A - B (console: the object at +0x50 of the
// penetration context, virtual slot 8).
struct MinkowskiSupport {
    virtual ~MinkowskiSupport() = default;
    // Support vertices of A along `direction` and of B along -direction (each in its own
    // space, w = vertex id) and B's vertex expressed in A's space.
    virtual void getSupport(const Vector4& direction, Vector4& pointA, Vector4& pointB,
                            Vector4& pointBInA) const = 0;
};

// Fills `vertex` with the Minkowski point furthest along `direction`.
void setSupportVertex(const MinkowskiSupport& support, const Vector4& direction,
                      ConvexPolytope::Vertex& vertex);

// Takes the Minkowski support points along +direction and -direction and keeps in `vertex`
// the one that lies further from `point` (measured along its own search direction).
// Returns that distance.
float setExtremeSupportVertex(const MinkowskiSupport& support, const Vector4& direction,
                              const Vector4& point, ConvexPolytope::Vertex& vertex);

// Result of the penetration (EPA) solve.
struct PenetrationResult {
    Vector4 normal;          // unit normal of the closest polytope face (points from the
                             // origin out of A - B)
    float depth = 0.0f;      // distance of that face from the origin
    const ConvexPolytope::Vertex* face[3] = {};   // its vertices
    Vector4 weights;         // barycentric weights of the origin's projection onto it
    bool converged = false;  // false when the expansion stopped early (pools full,
                             // ambiguous horizon, iteration cap)
};

// Expanding-polytope penetration solve over the overlapping shapes behind `support`.
// `start` holds 1..4 Minkowski vertices of the overlapping simplex found by GJK; they are
// blown up to a tetrahedron, which is then grown towards the face nearest the origin
// until the support point along that face's normal gains no more than `epsilon`.
// Returns false when no tetrahedron enclosing volume could be built.
bool solvePenetration(const MinkowskiSupport& support, const ConvexPolytope::Vertex* start,
                      int numStart, float epsilon, ConvexPolytope& polytope,
                      PenetrationResult& result);

// Over every pair of triangle planes (one from each polytope, normals not more than
// 120 degrees apart) finds the point of the intersection of the two planes nearest to the
// origin, keeping the pair whose point is closest. Writes the combined direction
// (normalised) to xyz of `separatingPlane` and the distance of that point to its w, and
// the winning triangles to faceA / faceB.
void findClosestPlanePair(const ConvexPolytope& a, const ConvexPolytope& b,
                          Vector4& separatingPlane, const ConvexPolytope::Face*& faceA,
                          const ConvexPolytope::Face*& faceB);

// Shortest escape out of the union of up to two overlapping Minkowski differences: the
// smallest translation of A that leaves it overlapping none of the children B[i]. The
// escape point is either on a face of one child's polytope outside the others, or on the
// line where a face plane of each child meets (findClosestPlanePair). Each child's polytope
// is grown along the faces involved until the support mapping adds nothing beyond
// `epsilon`.
struct UnionPenetrationResult {
    static constexpr int kMaxChildren = 2;
    Vector4 normal;          // unit escape direction
    float depth = 0.0f;      // escape distance
    int numChildren = 0;
    // Per child: the face of its polytope nearest the escape point (null when the child
    // does not bound it) and the barycentric weights of the escape point projected onto it.
    const ConvexPolytope::Face* face[kMaxChildren] = {};
    Vector4 weights[kMaxChildren];
    bool converged = false;
};

bool solveUnionPenetration(const MinkowskiSupport* const* supports,
                           const ConvexPolytope::Vertex* const* starts, const int* numStarts,
                           int numChildren, float epsilon, ConvexPolytope* polytopes,
                           UnionPenetrationResult& result);

} // namespace hk

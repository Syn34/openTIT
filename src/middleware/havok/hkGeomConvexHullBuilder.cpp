// hkGeomConvexHullBuilder; see hkGeomConvexHullBuilder.h.
#include "middleware/havok/hkGeomConvexHullBuilder.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <map>

#include "middleware/havok/hkgpConvexHull.h"

namespace hk {

// @func 0x00A26640 hkGeomHull::hkGeomHull
GeomHull::GeomHull() { edges.reserve(128); }

namespace GeomConvexHullBuilder {
namespace {

constexpr float kUnused = 1.0f;          // w of a vertex that no longer takes part
constexpr float kInHull = 2.0f;          // w of a vertex the current hull uses
constexpr float kDegenerateSquared = 1e-6f;

float length3(const Vector4& v) { return std::sqrt(v.lengthSquared3()); }

Vector4 normalized(const Vector4& v)
{
    const float length = length3(v);
    return length > 0.0f ? Vector4{v.x / length, v.y / length, v.z / length, 0.0f} : Vector4{};
}

float distanceTo(const Vector4& plane, const Vector4& p) { return plane.dot3(p) + plane.w; }

void addEdge(GeomHull& hull, int vertex, int mirror, int next)
{
    GeomEdge edge;
    edge.vertex = std::uint16_t(vertex);
    edge.mirror = std::uint16_t(mirror);
    edge.next = std::uint16_t(next);
    hull.edges.push_back(edge);
}

// Half-edges of a closed triangle list (three vertices each).
void buildFromTriangles(GeomHull& hull, const std::vector<int>& triangles)
{
    hull.edges.clear();
    std::map<std::pair<int, int>, int> edgeFrom;
    for (std::size_t i = 0; i < triangles.size(); i += 3)
        for (int k = 0; k < 3; ++k)
            edgeFrom[{triangles[i + k], triangles[i + (k + 1) % 3]}] = int(i) + k;
    for (std::size_t i = 0; i < triangles.size(); i += 3)
        for (int k = 0; k < 3; ++k) {
            const int from = triangles[i + k], to = triangles[i + (k + 1) % 3];
            addEdge(hull, from, edgeFrom[{to, from}], int(i) + (k + 1) % 3);
        }
}

} // namespace

// Lexicographic order of points.
// @func 0x00A12268 hkgpMesh lexicographic vertex ordering (sort predicate)
static bool lexicographicLess(const Vector4& a, const Vector4& b)
{
    if (a.x != b.x)
        return a.x < b.x;
    if (a.y != b.y)
        return a.y < b.y;
    return a.z < b.z;
}

// @func 0x00A12C48 hkAlgorithm::quickSortRecursive<hkVector4> (lexicographic)
static void sortLexicographic(std::vector<Vector4>& points)
{
    std::sort(points.begin(), points.end(), lexicographicLess);
}

// @func 0x00A26598 hkGeomConvexHullBuilder::buildSingle
void buildSingle(GeomHull& hull, int vertex)
{
    hull.edges.clear();
    addEdge(hull, vertex, 0, 0);
}

// @func 0x00A266D0 hkGeomConvexHullBuilder::buildTwo
void buildTwo(GeomHull& hull, int a, int b)
{
    hull.edges.clear();
    addEdge(hull, a, 1, 1);
    addEdge(hull, b, 0, 0);
}

// @func 0x00A267F8 hkGeomConvexHullBuilder::buildTriangle
void buildTriangle(GeomHull& hull, int a, int b, int c)
{
    const Vector4 ab = hull.vertexBase[b] - hull.vertexBase[a];
    const Vector4 bc = hull.vertexBase[c] - hull.vertexBase[b];
    const Vector4 ca = hull.vertexBase[a] - hull.vertexBase[c];
    if ((normalized(ab) - normalized(bc)).lengthSquared3() < kDegenerateSquared ||
        (normalized(bc) - normalized(ca)).lengthSquared3() < kDegenerateSquared ||
        (normalized(ca) - normalized(ab)).lengthSquared3() < kDegenerateSquared) {
        // On one line: the longest side holds the third point.
        const float lab = ab.lengthSquared3(), lbc = bc.lengthSquared3(), lca = ca.lengthSquared3();
        if (lab >= lbc && lab >= lca)
            buildTwo(hull, a, b);
        else if (lbc >= lca)
            buildTwo(hull, b, c);
        else
            buildTwo(hull, c, a);
        return;
    }
    // Both sides of the triangle, as half-edge pairs.
    hull.edges.clear();
    addEdge(hull, a, 1, 2);
    addEdge(hull, b, 0, 5);
    addEdge(hull, b, 3, 4);
    addEdge(hull, c, 2, 1);
    addEdge(hull, c, 5, 0);
    addEdge(hull, a, 4, 3);
}

// NOTE: the console halves the range, builds both halves and wraps them together (with
// floats, hence its retries). Here the range goes through the exact-integer builder of
// hkgpConvexHull, which gives the same hull in one go.
// @func 0x00A16340 hkGeomConvexHullBuilder::buildHull
void buildHull(const Tolerances& tolerances, std::vector<Vector4>& vertices, int first, int last, GeomHull& hull)
{
    hull.vertexBase = vertices.data();
    for (;;) {
        hull.edges.clear();
        std::vector<int> active;
        for (int i = first; i <= last; ++i)
            if (vertices[i].w == 0.0f)
                active.push_back(i);
        if (active.empty())
            return;
        if (active.size() == 1)
            return buildSingle(hull, active[0]);
        if (active.size() == 2)
            return buildTwo(hull, active[0], active[1]);
        if (active.size() == 3)
            return buildTriangle(hull, active[0], active[1], active[2]);

        std::vector<Vector4> points;
        points.reserve(active.size());
        for (int i : active)
            points.push_back({vertices[i].x, vertices[i].y, vertices[i].z, 0.0f});
        gpconvexhull::BuildConfig config;
        config.allowLowerDimensions = true;
        config.setSourceIndices = true;
        config.buildIndices = false;
        gpconvexhull::ConvexHull solid;
        solid.setGridSize(gpconvexhull::ConvexHull::kFineGrid);
        const int dimensions = solid.build(points.data(), int(points.size()), config);
        const auto vertexOf = [&](int v) { return active[solid.data().sourceIndex(v)]; };
        const std::vector<int>& outline = solid.data().outline;
        if (dimensions == 0)
            return buildSingle(hull, vertexOf(outline[0]));

        std::vector<int> triangles;
        if (dimensions == 1) {
            buildTwo(hull, vertexOf(outline[0]), vertexOf(outline[1]));
        } else if (dimensions == 2) {
            // A flat hull: the outline filled from both sides. The far side fans out from
            // the next corner, so that no inner edge is used by both.
            const std::size_t n = outline.size();
            const auto corner = [&](std::size_t i) { return vertexOf(outline[i % n]); };
            for (std::size_t i = 1; i + 1 < n; ++i) {
                triangles.insert(triangles.end(), {corner(0), corner(i), corner(i + 1)});
                triangles.insert(triangles.end(), {corner(1), corner(i + 2), corner(i + 1)});
            }
        } else {
            for (const gpconvexhull::HullMesh::Triangle& t : solid.data().triangles())
                if (t.alive)
                    triangles.insert(triangles.end(),
                                     {vertexOf(t.vertex[0]), vertexOf(t.vertex[1]), vertexOf(t.vertex[2])});
        }
        if (!triangles.empty())
            buildFromTriangles(hull, triangles);

        // Without the flat points the hull may show others.
        if (!markFlatVertices(tolerances, vertices, first, last, hull))
            return;
    }
}

// @func 0x00A14B78 hkGeomConvexHullBuilder::markFlatVertices
bool markFlatVertices(const Tolerances& tolerances, std::vector<Vector4>& vertices, int first, int last,
                      GeomHull& hull)
{
    if (!tolerances.removeFlatVertices)
        return false;
    bool marked = false;

    // Points on the line of an edge: only the two outermost stay.
    for (std::size_t i = 0; i < hull.edges.size(); ++i) {
        const GeomEdge& edge = hull.edges[i];
        if (edge.mirror < i)
            continue;
        int start = edge.vertex, end = hull.edges[edge.mirror].vertex;
        if (start == end || vertices[start].w != 0.0f || vertices[end].w != 0.0f)
            continue;
        const Vector4 origin = vertices[start];
        const Vector4 direction = vertices[end] - origin;
        float low = 1e-6f, high = direction.lengthSquared3();
        const int edgeStart = start, edgeEnd = end;
        std::vector<int> between;
        for (int k = first; k <= last; ++k) {
            if (k == edgeStart || k == edgeEnd || vertices[k].w != 0.0f)
                continue;
            const Vector4 offset = vertices[k] - origin;
            if (direction.cross(offset).lengthSquared3() >= tolerances.collinearSquared)
                continue;
            const float along = direction.dot3(offset);
            if (along < low) {
                between.push_back(start);
                start = k;
                low = along;
            } else if (along > high) {
                between.push_back(end);
                end = k;
                high = along;
            } else {
                between.push_back(k);
            }
        }
        for (int k : between)
            if (k != start && k != end) {
                vertices[k].w = kUnused;
                marked = true;
            }
    }

    // Points whose faces all look the same way.
    if (last - first <= 2 || hull.edges.size() <= 2)
        return marked;
    std::map<int, int> edgeAt;
    for (std::size_t i = 0; i < hull.edges.size(); ++i)
        edgeAt[hull.edges[i].vertex] = int(i);
    for (const auto& [vertex, firstEdge] : edgeAt) {
        if (vertices[vertex].w != 0.0f)
            continue;
        std::vector<Vector4> normals;
        Vector4 sum{};
        int edge = firstEdge;
        do {
            const GeomEdge& out = hull.edges[edge];
            const GeomEdge& next = hull.edges[out.next];
            const Vector4 normal =
                normalized((vertices[next.vertex] - vertices[vertex])
                               .cross(vertices[hull.edges[next.next].vertex] - vertices[vertex]));
            normals.push_back(normal);
            sum = sum + normal;
            edge = hull.edges[out.mirror].next;   // the next edge leaving the vertex
        } while (edge != firstEdge);
        if (sum.lengthSquared3() <= tolerances.flatVertex)
            continue;
        const Vector4 mean = normalized(sum);
        if (std::all_of(normals.begin(), normals.end(),
                        [&](const Vector4& n) { return n.dot3(mean) >= 1.0f - tolerances.flatVertex; })) {
            vertices[vertex].w = kUnused;
            marked = true;
        }
    }
    return marked;
}

// @func 0x00A1A3D0 hkGeomConvexHullBuilder::computePlanes
void computePlanes(const Tolerances& tolerances, const GeomHull& hull, const std::vector<Vector4>& vertices,
                   std::vector<Vector4>& planes, std::vector<GeomTriangle>& triangles, bool& flat)
{
    planes.clear();
    triangles.clear();
    flat = false;
    const int count = int(hull.edges.size());
    std::vector<Vector4> normalOf(count);   // per half-edge; zero for slivers
    for (int i = 0; i < count; ++i) {
        const int second = hull.edges[i].next, third = hull.edges[second].next;
        if (i >= second || i >= third)
            continue;   // each triangle once, from its first edge
        const Vector4& a = vertices[hull.edges[i].vertex];
        const Vector4& b = vertices[hull.edges[second].vertex];
        const Vector4& c = vertices[hull.edges[third].vertex];
        const Vector4 ab = normalized(b - a), bc = normalized(c - b), ca = normalized(a - c);
        const Vector4 sum = ab.cross(bc) + bc.cross(ca) + ca.cross(ab);
        if (sum.lengthSquared3() < tolerances.collinearSquared)
            continue;
        Vector4 plane = normalized(sum);
        triangles.push_back({plane, {i, second, third}});
        normalOf[i] = normalOf[second] = normalOf[third] = plane;
        plane.w = -plane.dot3(a);
        planes.push_back(plane);
    }

    // Two faces back to back share an edge of a flat hull's outline.
    for (int i = 0; i < count; ++i) {
        const int mirror = hull.edges[i].mirror;
        if (mirror < i || normalOf[i].lengthSquared3() == 0.0f || normalOf[mirror].lengthSquared3() == 0.0f)
            continue;
        if ((normalOf[i] + normalOf[mirror]).lengthSquared3() >= tolerances.opposingNormalSquared)
            continue;
        flat = true;
        const Vector4& a = vertices[hull.edges[i].vertex];
        const Vector4& b = vertices[hull.edges[mirror].vertex];
        Vector4 plane = normalized((b - a).cross(normalOf[i]));
        plane.w = -plane.dot3(a);
        planes.push_back(plane);
    }

    sortLexicographic(planes);
    planes.erase(std::unique(planes.begin(), planes.end(),
                             [](const Vector4& a, const Vector4& b) {
                                 const Vector4 d = a - b;
                                 return d.dot4(d) < kDegenerateSquared;
                             }),
                 planes.end());
}

// @func 0x00A25A58 hkGeomConvexHullBuilder::isValid
bool isValid(const Tolerances& tolerances, const Vector4* points, int count, const GeomHull& hull,
             const std::vector<Vector4>& vertices)
{
    std::vector<Vector4> all(points, points + count);
    std::vector<Vector4> corners = vertices;
    if (tolerances.normalizeInput) {
        // Judge both in the points' unit box.
        Vector4 extents, centre;
        normalizePoints(all, extents, centre);
        for (Vector4& p : corners)
            p = {(p.x - centre.x) / extents.x, (p.y - centre.y) / extents.y, (p.z - centre.z) / extents.z, p.w};
    }
    std::vector<Vector4> planes;
    std::vector<GeomTriangle> triangles;
    bool flat = false;
    computePlanes(tolerances, hull, corners, planes, triangles, flat);

    const auto inside = [&](const std::vector<Vector4>& set) {
        return std::all_of(planes.begin(), planes.end(), [&](const Vector4& plane) {
            return std::all_of(set.begin(), set.end(),
                               [&](const Vector4& p) { return distanceTo(plane, p) < tolerances.containment; });
        });
    };
    if (!inside(all) || !inside(corners))
        return false;

    // Closed: every half-edge is undone by its mirror.
    const int edges = int(hull.edges.size());
    if (edges <= 2)
        return true;   // a point or a line
    for (int i = 0; i < edges; ++i) {
        const GeomEdge& edge = hull.edges[i];
        const GeomEdge& mirror = hull.edges[edge.mirror];
        if (mirror.mirror != i || edge.mirror == i || mirror.vertex != hull.edges[edge.next].vertex)
            return false;
        if (hull.edges[hull.edges[edge.next].next].next != i)
            return false;
    }
    // Euler: V - E + F = 2 with E = half-edges / 2 and F = half-edges / 3.
    return int(vertices.size()) - edges / 2 + edges / 3 == 2;
}

// @func 0x00A13BC0 hkGeomConvexHullBuilder::normalizePoints
void normalizePoints(std::vector<Vector4>& points, Vector4& extents, Vector4& centre)
{
    if (points.empty()) {
        extents = {1.0f, 1.0f, 1.0f, 0.0f};
        centre = {};
        return;
    }
    Vector4 low = points[0], high = points[0];
    for (const Vector4& p : points) {
        low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z), 0.0f};
        high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z), 0.0f};
    }
    centre = (low + high) * 0.5f;
    // A flat direction keeps its size.
    const auto sizeOf = [](float extent) { return extent > FLT_EPSILON ? extent : 1.0f; };
    extents = {sizeOf(high.x - low.x), sizeOf(high.y - low.y), sizeOf(high.z - low.z), 0.0f};
    centre.w = 0.0f;
    for (Vector4& p : points)
        p = {(p.x - centre.x) / extents.x, (p.y - centre.y) / extents.y, (p.z - centre.z) / extents.z, 0.0f};
}

// @func 0x00A122E0 hkGeomConvexHullBuilder::restorePoints
void restorePoints(std::vector<Vector4>& points, const Vector4& extents, const Vector4& centre)
{
    for (Vector4& p : points)
        p = {p.x * extents.x + centre.x, p.y * extents.y + centre.y, p.z * extents.z + centre.z, 0.0f};
}

namespace {

// Drops points closer than the weld distance to an earlier one.
void weldPoints(std::vector<Vector4>& points, float distanceSquared)
{
    sortLexicographic(points);
    const float reach = std::sqrt(distanceSquared);
    std::vector<Vector4> kept;
    for (const Vector4& p : points) {
        bool duplicate = false;
        for (std::size_t i = kept.size(); i-- > 0 && !duplicate;) {
            if (kept[i].x < p.x - reach)
                break;
            duplicate = (kept[i] - p).lengthSquared3() < distanceSquared;
        }
        if (!duplicate)
            kept.push_back({p.x, p.y, p.z, 0.0f});
    }
    points.swap(kept);
}

// Drops points that lie between two others on a line.
void dropCollinearPoints(std::vector<Vector4>& points)
{
    constexpr float kSineSquared = 0.001f;
    const std::size_t count = points.size();
    for (std::size_t i = 0; i < count; ++i)
        for (std::size_t j = i + 1; j < count; ++j)
            for (std::size_t k = j + 1; k < count; ++k) {
                std::size_t corner[3] = {i, j, k};
                for (int middle = 0; middle < 3; ++middle) {
                    Vector4& p = points[corner[middle]];
                    const Vector4& a = points[corner[(middle + 1) % 3]];
                    const Vector4& b = points[corner[(middle + 2) % 3]];
                    if (p.w != 0.0f || a.w != 0.0f || b.w != 0.0f)
                        continue;
                    const Vector4 before = normalized(p - a), after = normalized(b - p);
                    if (before.cross(after).lengthSquared3() < kSineSquared && before.dot3(after) > 0.0f)
                        p.w = kUnused;
                }
            }
    points.erase(std::remove_if(points.begin(), points.end(), [](const Vector4& p) { return p.w != 0.0f; }),
                 points.end());
}

// Keeps the vertices the hull uses and renumbers its edges.
void compactVertices(GeomHull& hull, std::vector<Vector4>& vertices)
{
    for (const GeomEdge& edge : hull.edges)
        vertices[edge.vertex].w = kInHull;
    std::vector<int> renumbered(vertices.size(), -1);
    int kept = 0;
    for (std::size_t i = 0; i < vertices.size(); ++i)
        if (vertices[i].w == kInHull) {
            renumbered[i] = kept;
            vertices[kept] = vertices[i];
            vertices[kept++].w = 0.0f;
        }
    vertices.resize(kept);
    for (GeomEdge& edge : hull.edges)
        edge.vertex = std::uint16_t(renumbered[edge.vertex]);
    hull.vertexBase = vertices.data();
}

} // namespace
} // namespace GeomConvexHullBuilder

// @func 0x00A1EB98 hkGeometryUtility::createConvexGeometry
void GeometryUtility::createConvexGeometry(const Vector4* points, int count, GeomHull& hull,
                                           std::vector<Vector4>& usedVertices, HullMode mode)
{
    using namespace GeomConvexHullBuilder;
    constexpr std::size_t kMaxCollinearSearch = 299;

    Tolerances tolerances;
    tolerances.removeCollinearInput = mode == HullMode::SimplifyInput;
    // A second attempt works in a unit box and drops flat points.
    for (int attempt = 0; attempt < 2; ++attempt) {
        usedVertices.assign(points, points + std::max(count, 0));
        Vector4 extents, centre;
        if (tolerances.normalizeInput)
            normalizePoints(usedVertices, extents, centre);
        weldPoints(usedVertices, tolerances.weldDistanceSquared);
        if (tolerances.removeCollinearInput && usedVertices.size() <= kMaxCollinearSearch)
            dropCollinearPoints(usedVertices);
        buildHull(tolerances, usedVertices, 0, int(usedVertices.size()) - 1, hull);
        compactVertices(hull, usedVertices);
        if (tolerances.normalizeInput) {
            restorePoints(usedVertices, extents, centre);
            hull.vertexBase = usedVertices.data();
        }
        if (mode == HullMode::SimplifyInput || isValid(tolerances, points, count, hull, usedVertices))
            return;
        tolerances.normalizeInput = true;
        tolerances.removeFlatVertices = true;
    }
}

} // namespace hk

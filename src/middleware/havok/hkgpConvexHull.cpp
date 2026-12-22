// hkgpConvexHull; see hkgpConvexHull.h.
#include "middleware/havok/hkgpConvexHull.h"

#include <algorithm>
#include <atomic>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <string>
#include <tuple>

#include "middleware/havok/hkBaseSystem.h"
#include "middleware/havok/hkDefaultError.h"

namespace hk::gpconvexhull {

namespace {

constexpr float kMinHalfExtent = 1e-5f;    // flat input still gets a grid of this size
constexpr float kPlaneTolerance = 1e-4f;   // allowed error of a unit normal's length
constexpr std::uint32_t kSourceIndexTag = 0x3F000000u;
constexpr int kMaxDiagonalizeIterations = 128;

const char* const kInternalsFile =
    "../../Common/Internal/GeometryProcessing/ConvexHull/hkgpConvexHullInternals.h";

void report(DefaultError::Message type, int errorId, const std::string& text, int line)
{
    if (DefaultError* reporter = hk::BaseSystem::error())
        reporter->message(type, errorId, text.c_str(), kInternalsFile, line);
}

Vector4 xyz(const Vector4& v) { return {v.x, v.y, v.z, 0.0f}; }
float length3(const Vector4& v) { return std::sqrt(v.lengthSquared3()); }

// Unit vector, or the input unchanged when it has no length.
Vector4 normalized(const Vector4& v)
{
    const float length = length3(v);
    return length > 0.0f ? xyz(v) * (1.0f / length) : v;
}

Vector4 planeThrough(const Vector4& normal, const Vector4& point)
{
    return {normal.x, normal.y, normal.z, -normal.dot3(point)};
}

float distanceTo(const Vector4& plane, const Vector4& point) { return plane.dot3(point) + plane.w; }

bool gridLess(const HullMesh::Vertex& a, const HullMesh::Vertex& b)
{
    return std::tie(a.grid[0], a.grid[1], a.grid[2]) < std::tie(b.grid[0], b.grid[1], b.grid[2]);
}

bool sameGrid(const HullMesh::Vertex& a, const HullMesh::Vertex& b)
{
    return a.grid[0] == b.grid[0] && a.grid[1] == b.grid[1] && a.grid[2] == b.grid[2];
}

// Orders vertices by grid position.
// @func 0x00A284F8 hkAlgorithm::quickSortRecursive<hkgpConvexHullImpl::Vertex>
void sortByGrid(std::vector<HullMesh::Vertex>& vertices)
{
    std::sort(vertices.begin(), vertices.end(), gridLess);
}

struct TriangleArea {
    int triangle;
    float area;
};

// Largest area first.
// @func 0x00A27890 hkAlgorithm::quickSortRecursive<triangle by area>
void sortByArea(std::vector<TriangleArea>& triangles)
{
    std::sort(triangles.begin(), triangles.end(),
              [](const TriangleArea& a, const TriangleArea& b) { return a.area > b.area; });
}

struct GridPlane {
    std::int64_t normal[3];
    std::int64_t offset;

    std::int64_t distance(const std::int32_t (&p)[3]) const
    {
        return normal[0] * p[0] + normal[1] * p[1] + normal[2] * p[2] + offset;
    }
    bool isNull() const { return (normal[0] | normal[1] | normal[2]) == 0; }
};

GridPlane gridPlane(const std::int32_t (&a)[3], const std::int32_t (&b)[3], const std::int32_t (&c)[3])
{
    const std::int64_t u[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
    const std::int64_t v[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
    GridPlane plane;
    plane.normal[0] = u[1] * v[2] - u[2] * v[1];
    plane.normal[1] = u[2] * v[0] - u[0] * v[2];
    plane.normal[2] = u[0] * v[1] - u[1] * v[0];
    plane.offset = -(plane.normal[0] * a[0] + plane.normal[1] * a[1] + plane.normal[2] * a[2]);
    return plane;
}

std::int64_t planeDistance(const HullMesh::Triangle& t, const std::int32_t (&p)[3])
{
    return t.normal[0] * p[0] + t.normal[1] * p[1] + t.normal[2] * p[2] + t.offset;
}

} // namespace

// @func 0x00A26EA8 hkgpConvexHull::BuildConfig::BuildConfig
BuildConfig::BuildConfig()
    : allowLowerDimensions(false), largestTrianglePlane(false), minCosAngle(0.99999f), setSourceIndices(false),
      buildIndices(true), buildMassProperties(false), sortInputs(true), internalInputs(false),
      checkForDegeneratedMassProperties(false), ensureContainment(false)
{
}

// ---------------------------------------------------------------------------
// Mesh

// @func 0x00A26EF0 hkgpAbstractMesh::~hkgpAbstractMesh
// @func 0x00A28208 hkgpAbstractMesh::~hkgpAbstractMesh (deleting)
HullMesh::~HullMesh() { HullMesh::clear(); }

// @func 0x00A28098 hkgpAbstractMesh::clear
void HullMesh::clear()
{
    m_vertices.clear();
    m_triangles.clear();
    m_freeVertices.clear();
    m_freeTriangles.clear();
    m_numVertices = 0;
    m_numTriangles = 0;
}

int HullMesh::addVertex(const Vertex& vertex)
{
    int slot;
    if (m_freeVertices.empty()) {
        slot = int(m_vertices.size());
        m_vertices.emplace_back();
    } else {
        slot = m_freeVertices.back();
        m_freeVertices.pop_back();
    }
    m_vertices[slot] = vertex;
    m_vertices[slot].references = 0;
    m_vertices[slot].index = -1;
    m_vertices[slot].alive = true;
    ++m_numVertices;
    return slot;
}

int HullMesh::addTriangle(int a, int b, int c)
{
    int slot;
    if (m_freeTriangles.empty()) {
        slot = int(m_triangles.size());
        m_triangles.emplace_back();
    } else {
        slot = m_freeTriangles.back();
        m_freeTriangles.pop_back();
    }
    Triangle triangle;
    triangle.vertex[0] = a;
    triangle.vertex[1] = b;
    triangle.vertex[2] = c;
    triangle.alive = true;
    const GridPlane plane = gridPlane(m_vertices[a].grid, m_vertices[b].grid, m_vertices[c].grid);
    std::copy(plane.normal, plane.normal + 3, triangle.normal);
    triangle.offset = plane.offset;
    for (int v : triangle.vertex)
        ++m_vertices[v].references;
    m_triangles[slot] = triangle;
    ++m_numTriangles;
    return slot;
}

void HullMesh::removeTriangle(int index)
{
    Triangle& triangle = m_triangles[index];
    for (const Link& link : triangle.link)
        if (link.triangle >= 0)
            m_triangles[link.triangle].link[link.edge] = {};
    for (int v : triangle.vertex) {
        if (--m_vertices[v].references != 0)
            continue;
        m_vertices[v].alive = false;
        m_freeVertices.push_back(v);
        --m_numVertices;
    }
    triangle = {};
    m_freeTriangles.push_back(index);
    --m_numTriangles;
}

void HullMesh::bind(int triangleA, int edgeA, int triangleB, int edgeB)
{
    m_triangles[triangleA].link[edgeA] = {triangleB, edgeB};
    m_triangles[triangleB].link[edgeB] = {triangleA, edgeA};
}

// ---------------------------------------------------------------------------
// Building

HullImpl::HullImpl()
{
    static std::atomic<std::uint32_t> nextId{0};
    id = nextId.fetch_add(1);
    reset(false);
}

void HullImpl::reset(bool keepProjectionPlane)
{
    clear();
    planes.clear();
    outline.clear();
    dimensions = -1;
    hasIndices = hasMassProperties = degeneratedMassProperties = false;
    volume = surfaceArea = 0.0f;
    centerOfMass = {};
    worldInertia = Matrix3::identity();
    principalFrame.rotation = {};
    static_cast<Matrix3&>(principalFrame.rotation) = Matrix3::identity();
    principalFrame.translation = {};
    principalInertia = {};
    m_hasCentroid = false;
    m_visit = 0;
    m_quantization = {};
    if (!keepProjectionPlane)
        m_projectionPlane = {};
}

Vector4 HullImpl::worldPosition(const Vertex& v) const
{
    const Quantization& q = m_quantization;
    return {float(v.grid[0]) * q.inverseScale.x + q.origin.x, float(v.grid[1]) * q.inverseScale.y + q.origin.y,
            float(v.grid[2]) * q.inverseScale.z + q.origin.z, 0.0f};
}

int HullImpl::sourceIndex(int vertex) const
{
    std::uint32_t tagged;
    std::memcpy(&tagged, &m_vertices[vertex].position.w, sizeof(tagged));
    return int(tagged & ~kSourceIndexTag);
}

const Vector4& HullImpl::centroid()
{
    if (!m_hasCentroid) {
        m_centroid = {};
        for (const Vertex& v : m_vertices)
            if (v.alive)
                m_centroid = m_centroid + worldPosition(v);
        if (m_numVertices > 0)
            m_centroid = m_centroid * (1.0f / float(m_numVertices));
        m_hasCentroid = true;
    }
    return m_centroid;
}

// Fits the grid to the points' bounding box.
void HullImpl::setQuantization(const Vector4* points, int count)
{
    float low[3] = {points[0].x, points[0].y, points[0].z};
    float high[3] = {low[0], low[1], low[2]};
    for (int i = 1; i < count; ++i) {
        const float p[3] = {points[i].x, points[i].y, points[i].z};
        for (int k = 0; k < 3; ++k) {
            low[k] = std::min(low[k], p[k]);
            high[k] = std::max(high[k], p[k]);
        }
    }
    float origin[3], scale[3];
    for (int k = 0; k < 3; ++k) {
        if (!(low[k] >= -FLT_MAX && high[k] <= FLT_MAX))
            report(DefaultError::Message::Error, 0x405A2174, "Input domain out of range", 0x22E);
        const float middle = (low[k] + high[k]) * 0.5f;
        if (high[k] - low[k] < kMinHalfExtent) {
            low[k] = std::min(low[k], middle - kMinHalfExtent);
            high[k] = std::max(high[k], middle + kMinHalfExtent);
        }
        const float half = (high[k] - low[k]) * 0.5f;
        origin[k] = low[k] + half;
        scale[k] = float(gridSize) / half;
    }
    m_quantization.origin = {origin[0], origin[1], origin[2], 0.0f};
    m_quantization.scale = {scale[0], scale[1], scale[2], 0.0f};
    m_quantization.inverseScale = {1.0f / scale[0], 1.0f / scale[1], 1.0f / scale[2], 0.0f};
}

void HullImpl::quantize(const Vector4* points, int count, std::vector<Vertex>& out) const
{
    const float high = float(gridSize), low = -high - 1.0f;
    const auto snap = [low, high](float value) {
        return std::int32_t(std::lround(std::clamp(value, low, high)));
    };
    out.resize(count);
    for (int i = 0; i < count; ++i) {
        Vertex& v = out[i];
        v = {};
        v.position = points[i];
        v.grid[0] = snap((points[i].x - m_quantization.origin.x) * m_quantization.scale.x);
        v.grid[1] = snap((points[i].y - m_quantization.origin.y) * m_quantization.scale.y);
        v.grid[2] = snap((points[i].z - m_quantization.origin.z) * m_quantization.scale.z);
        if (config.setSourceIndices) {
            const std::uint32_t tagged = kSourceIndexTag | std::uint32_t(i);
            std::memcpy(&v.position.w, &tagged, sizeof(tagged));
        }
    }
}

// The hull is grown at the highest dimension the point count allows; when the points
// turn out to be flat, straight or all the same, the next lower dimension is tried.
// @func 0x00A2BB58 hkgpConvexHullImpl::build
int HullImpl::build(const Vector4* points, int count, bool planar, const Quantization* quantization)
{
    reset(planar);
    if (count <= 0)
        return dimensions;
    if (quantization)
        m_quantization = *quantization;
    else if (!config.internalInputs)
        setQuantization(points, count);

    std::vector<Vertex> input;
    quantize(points, count, input);
    if (config.sortInputs && !planar)
        sortByGrid(input);

    dimensions = planar ? 2 : std::min(count - 1, 3);
    if (dimensions == 3) {
        dimensions = buildSolid(input);
        if (dimensions != 3 && !config.allowLowerDimensions)
            dimensions = -1;
    } else if (dimensions == 2 && !planar) {
        const Vector4 normal = (points[1] - points[0]).cross(points[2] - points[0]);
        m_projectionPlane = planeThrough(normalized(normal), points[0]);
    }
    if (dimensions == 2)
        dimensions = buildOutline(input);
    if (dimensions == 1)
        dimensions = buildLine(input);
    if (dimensions == 0)
        outline.push_back(addVertex(input.front()));

    if (dimensions != -1) {
        if (config.buildIndices)
            buildIndices();
        if (config.buildMassProperties)
            buildMassProperties();
    }
    return dimensions;
}

// Keeps the two ends of a straight row of points.
int HullImpl::buildLine(std::vector<Vertex>& input)
{
    // Along a line the grid order is the order along the line.
    const auto ends = std::minmax_element(input.begin(), input.end(), gridLess);
    if (sameGrid(*ends.first, *ends.second))
        return 0;
    outline.push_back(addVertex(*ends.first));
    outline.push_back(addVertex(*ends.second));
    return 1;
}

// Outline of the points as seen along the projection plane's normal (monotone chain on
// the grid), counter-clockwise around that normal.
int HullImpl::buildOutline(std::vector<Vertex>& input)
{
    // Grid space is stretched per axis: normals transform with the inverse scale.
    const float normal[3] = {m_projectionPlane.x * m_quantization.inverseScale.x,
                             m_projectionPlane.y * m_quantization.inverseScale.y,
                             m_projectionPlane.z * m_quantization.inverseScale.z};
    int drop = 0;
    for (int k = 1; k < 3; ++k)
        if (std::fabs(normal[k]) > std::fabs(normal[drop]))
            drop = k;
    const int u = (drop + 1) % 3, v = (drop + 2) % 3;

    std::sort(input.begin(), input.end(), [u, v](const Vertex& a, const Vertex& b) {
        return std::tie(a.grid[u], a.grid[v]) < std::tie(b.grid[u], b.grid[v]);
    });
    const auto turn = [u, v](const Vertex& a, const Vertex& b, const Vertex& c) {
        return std::int64_t(b.grid[u] - a.grid[u]) * (c.grid[v] - a.grid[v]) -
               std::int64_t(b.grid[v] - a.grid[v]) * (c.grid[u] - a.grid[u]);
    };
    std::vector<const Vertex*> chain;
    const auto extend = [&](const Vertex& point, std::size_t keep) {
        while (chain.size() > keep && turn(*chain[chain.size() - 2], *chain.back(), point) <= 0)
            chain.pop_back();
        chain.push_back(&point);
    };
    for (const Vertex& point : input)
        extend(point, 1);
    const std::size_t lower = chain.size();
    for (std::size_t i = input.size() - 1; i-- > 0;)
        extend(input[i], lower);
    chain.pop_back();   // the first point again
    if (chain.size() < 3)
        return 1;

    if (normal[drop] < 0.0f)
        std::reverse(chain.begin(), chain.end());
    for (const Vertex* point : chain)
        outline.push_back(addVertex(*point));
    return 2;
}

int HullImpl::buildSolid(std::vector<Vertex>& input)
{
    // A first tetrahedron: a point, one apart from it, one off their line, one off their
    // plane.
    const int count = int(input.size());
    int corner[4] = {0, -1, -1, -1};
    GridPlane base{};
    for (int i = 1; i < count && corner[3] < 0; ++i) {
        if (corner[1] < 0) {
            if (!sameGrid(input[0], input[i]))
                corner[1] = i;
        } else if (corner[2] < 0) {
            base = gridPlane(input[0].grid, input[corner[1]].grid, input[i].grid);
            if (!base.isNull())
                corner[2] = i;
        } else if (base.distance(input[i].grid) != 0) {
            corner[3] = i;
        }
    }
    if (corner[3] < 0) {
        if (corner[2] < 0)
            return corner[1] < 0 ? 0 : 1;
        // Flat: remember the plane for the outline.
        const double n[3] = {double(base.normal[0]) * m_quantization.scale.x,
                             double(base.normal[1]) * m_quantization.scale.y,
                             double(base.normal[2]) * m_quantization.scale.z};
        const double length = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        const Vector4 normal{float(n[0] / length), float(n[1] / length), float(n[2] / length), 0.0f};
        m_projectionPlane = planeThrough(normal, worldPosition(input[0]));
        return 2;
    }

    int v[4];
    for (int i = 0; i < 4; ++i)
        v[i] = addVertex(input[corner[i]]);
    if (base.distance(input[corner[3]].grid) > 0)
        std::swap(v[0], v[1]);   // the fourth corner lies behind (v0, v1, v2)
    const int bottom = addTriangle(v[0], v[1], v[2]);
    int side[3];
    for (int i = 0; i < 3; ++i)
        side[i] = addTriangle(v[(i + 1) % 3], v[i], v[3]);
    for (int i = 0; i < 3; ++i) {
        bind(bottom, i, side[i], 0);
        bind(side[i], 1, side[(i + 2) % 3], 2);
    }

    // The remaining points, last first.
    for (int i = count - 1; i > 0; --i)
        if (i != corner[1] && i != corner[2] && i != corner[3])
            insertPoint(input[i]);
    return 3;
}

// Replaces the faces the point sees (or lies on) by a fan from the point to their
// border. Points inside the hull or on it change nothing.
// @func 0x00A27188 hkgpConvexHullImpl::removeVisibleTriangles
void HullImpl::insertPoint(const Vertex& point)
{
    int seed = -1;
    for (int i = 0; i < int(m_triangles.size()) && seed < 0; ++i)
        if (m_triangles[i].alive && planeDistance(m_triangles[i], point.grid) > 0)
            seed = i;
    if (seed < 0)
        return;

    ++m_visit;
    std::vector<int> visible{seed};
    m_triangles[seed].visited = m_visit;
    struct BorderEdge {
        int from, to;   // along the face that stays
        Link kept;
    };
    std::vector<BorderEdge> border;
    for (std::size_t i = 0; i < visible.size(); ++i) {
        for (const Link link : m_triangles[visible[i]].link) {
            Triangle& next = m_triangles[link.triangle];
            if (next.visited == m_visit)
                continue;
            if (planeDistance(next, point.grid) < 0) {
                border.push_back({next.vertex[link.edge], next.vertex[(link.edge + 1) % 3], link});
                continue;
            }
            next.visited = m_visit;
            visible.push_back(link.triangle);
        }
    }

    // The fan is added first so that the border's vertices stay in use throughout.
    const int apex = addVertex(point);
    std::vector<std::pair<int, int>> fan;   // (border vertex the triangle starts at, triangle)
    fan.reserve(border.size());
    for (const BorderEdge& edge : border)
        fan.push_back({edge.from, addTriangle(apex, edge.to, edge.from)});
    for (int t : visible)
        removeTriangle(t);
    for (std::size_t i = 0; i < border.size(); ++i) {
        const int triangle = fan[i].second;
        bind(triangle, 1, border[i].kept.triangle, border[i].kept.edge);
        const auto next = std::find_if(fan.begin(), fan.end(),
                                       [&](const std::pair<int, int>& f) { return f.first == border[i].to; });
        if (next != fan.end())
            bind(triangle, 0, next->second, 2);
    }
}

// ---------------------------------------------------------------------------
// Planes

// Numbers the vertices and builds the planes. Triangles are taken largest first; each
// gathers the neighbours that face the same way (within minCosAngle) into its plane.
// @func 0x00A28BA0 hkgpConvexHullImpl::buildIndices
void HullImpl::buildIndices()
{
    if (hasIndices)
        return;
    int nextIndex = 0;
    if (dimensions < 3) {
        for (int v : outline)
            m_vertices[v].index = nextIndex++;
    } else {
        for (Vertex& v : m_vertices)
            if (v.alive)
                v.index = nextIndex++;
    }

    planes.clear();
    if (dimensions == 3) {
        std::vector<Vector4> facePlanes(m_triangles.size());
        std::vector<TriangleArea> order;
        for (int i = 0; i < int(m_triangles.size()); ++i) {
            Triangle& t = m_triangles[i];
            if (!t.alive)
                continue;
            t.planeIndex = -1;
            const Vector4 a = worldPosition(m_vertices[t.vertex[0]]);
            const Vector4 cross = (worldPosition(m_vertices[t.vertex[1]]) - a)
                                      .cross(worldPosition(m_vertices[t.vertex[2]]) - a);
            facePlanes[i] = planeThrough(normalized(cross), a);
            order.push_back({i, length3(cross)});
        }
        sortByArea(order);
        std::vector<int> pending;
        for (const TriangleArea& entry : order) {
            if (m_triangles[entry.triangle].planeIndex != -1)
                continue;
            const int planeIndex = int(planes.size());
            const Vector4 plane = facePlanes[entry.triangle];
            planes.push_back(plane);
            m_triangles[entry.triangle].planeIndex = planeIndex;
            pending.assign(1, entry.triangle);
            while (!pending.empty()) {
                const int current = pending.back();
                pending.pop_back();
                for (const Link& link : m_triangles[current].link) {
                    Triangle& next = m_triangles[link.triangle];
                    if (next.planeIndex != -1)
                        continue;
                    // Slivers without a proper normal join whatever plane reaches them.
                    const Vector4& n = facePlanes[link.triangle];
                    const bool proper = std::fabs(n.lengthSquared3() - 1.0f) < kPlaneTolerance;
                    if (proper && n.dot3(plane) < config.minCosAngle)
                        continue;
                    next.planeIndex = planeIndex;
                    pending.push_back(link.triangle);
                }
            }
        }
    } else if (dimensions == 2) {
        const Vector4 middle = centroid();
        for (std::size_t i = 0; i < outline.size(); ++i) {
            const Vector4 a = worldPosition(m_vertices[outline[i]]);
            const Vector4 b = worldPosition(m_vertices[outline[(i + 1) % outline.size()]]);
            Vector4 plane = planeThrough(normalized(m_projectionPlane.cross(b - a)), a);
            if (distanceTo(plane, middle) > 0.0f)
                plane = plane * -1.0f;
            planes.push_back(plane);
        }
    } else if (dimensions == 1) {
        const Vector4 a = worldPosition(m_vertices[outline[0]]);
        const Vector4 b = worldPosition(m_vertices[outline[1]]);
        const Vector4 direction = normalized(b - a);
        planes.push_back(planeThrough(direction, b));
        planes.push_back(planeThrough(direction * -1.0f, a));
    }

    if (config.ensureContainment)
        for (const Vertex& v : m_vertices)
            if (v.alive)
                for (Vector4& plane : planes)
                    plane.w -= std::max(distanceTo(plane, v.position), 0.0f);
    hasIndices = true;
}

// ---------------------------------------------------------------------------
// Mass properties

void HullImpl::buildMassProperties()
{
    if (hasMassProperties)
        return;
    degeneratedMassProperties = false;
    if (dimensions == 3)
        solidMassProperties();
    else if (dimensions == 2)
        outlineMassProperties();
    hasMassProperties = true;
}

// Area and centre of an outline; it has no volume and keeps the unit inertia.
void HullImpl::outlineMassProperties()
{
    const Vector4 a = worldPosition(m_vertices[outline[0]]);
    float total = 0.0f;
    Vector4 weighted{};
    for (std::size_t i = 1; i + 1 < outline.size(); ++i) {
        const Vector4 u = worldPosition(m_vertices[outline[i]]) - a;
        const Vector4 v = worldPosition(m_vertices[outline[i + 1]]) - a;
        const float doubleArea = std::fabs(m_projectionPlane.dot3(u.cross(v)));
        total += doubleArea;
        weighted = weighted + (u + v) * (doubleArea / 3.0f);
    }
    surfaceArea = total * 0.5f;
    centerOfMass = total > 0.0f ? a + weighted * (1.0f / total) : a;
    principalInertia = {1.0f, 1.0f, 1.0f, 0.0f};
}

// Sums signed tetrahedra from the centroid to each face.
void HullImpl::solidMassProperties()
{
    const Vector4 reference = centroid();
    float total = 0.0f, doubleArea = 0.0f;   // total: six times the volume
    Vector4 weighted{};
    // Second moments times 60: xx, yy, zz and (times 120) xy, yz, zx.
    float square[3] = {}, product[3] = {};
    for (const Triangle& t : m_triangles) {
        if (!t.alive)
            continue;
        Vector4 corner[3];
        for (int i = 0; i < 3; ++i)
            corner[i] = worldPosition(m_vertices[t.vertex[i]]) - reference;
        const float det = corner[0].dot3(corner[1].cross(corner[2]));
        const Vector4 sum = corner[0] + corner[1] + corner[2];
        total += det;
        doubleArea += length3((corner[1] - corner[0]).cross(corner[2] - corner[0]));
        weighted = weighted + sum * det;

        const float s[3] = {sum.x, sum.y, sum.z};
        const float p[3][3] = {{corner[0].x, corner[1].x, corner[2].x},
                               {corner[0].y, corner[1].y, corner[2].y},
                               {corner[0].z, corner[1].z, corner[2].z}};
        const auto dot = [&p](int a, int b) {
            return p[a][0] * p[b][0] + p[a][1] * p[b][1] + p[a][2] * p[b][2];
        };
        for (int k = 0; k < 3; ++k) {
            const int next = (k + 1) % 3;
            square[k] += det * 0.5f * (s[k] * s[k] + dot(k, k));
            product[k] += det * (s[k] * s[next] + dot(k, next));
        }
    }

    volume = total / 6.0f;
    surfaceArea = doubleArea * 0.5f;
    const Vector4 offset = total != 0.0f ? weighted * (1.0f / (4.0f * total)) : Vector4{};
    centerOfMass = reference + offset;
    principalFrame.translation = centerOfMass;

    if (config.checkForDegeneratedMassProperties) {
        // The centre of mass must be behind every face.
        float outside = 0.0f;
        if (hasIndices) {
            for (const Vector4& plane : planes)
                outside = std::max(outside, distanceTo(plane, centerOfMass));
        } else {
            for (const Triangle& t : m_triangles) {
                if (!t.alive)
                    continue;
                const Vector4 a = worldPosition(m_vertices[t.vertex[0]]);
                const Vector4 normal = normalized((worldPosition(m_vertices[t.vertex[1]]) - a)
                                                      .cross(worldPosition(m_vertices[t.vertex[2]]) - a));
                outside = std::max(outside, normal.dot3(centerOfMass - a));
            }
        }
        if (outside > 0.0f)
            degeneratedMassProperties = true;
    }

    if (volume <= FLT_EPSILON) {
        volume = 0.0f;
        degeneratedMassProperties = true;
        worldInertia = {};
        principalInertia = {};
        return;
    }

    // Unit-mass inertia about the reference point, moved to the centre of mass.
    const float xx = square[0] / (10.0f * total), yy = square[1] / (10.0f * total), zz = square[2] / (10.0f * total);
    const float xy = product[0] / (20.0f * total), yz = product[1] / (20.0f * total), zx = product[2] / (20.0f * total);
    const float dx = offset.x, dy = offset.y, dz = offset.z;
    const float mxx = xx - dx * dx, myy = yy - dy * dy, mzz = zz - dz * dz;
    const float mxy = xy - dx * dy, myz = yz - dy * dz, mzx = zx - dz * dx;
    worldInertia.col[0] = {myy + mzz, -mxy, -mzx, 0.0f};
    worldInertia.col[1] = {-mxy, mxx + mzz, -myz, 0.0f};
    worldInertia.col[2] = {-mzx, -myz, mxx + myy, 0.0f};

    if (!worldInertia.diagonalizeSymmetric(principalFrame.rotation, principalInertia, kMaxDiagonalizeIterations,
                                           FLT_EPSILON)) {
        degeneratedMassProperties = true;
        static_cast<Matrix3&>(principalFrame.rotation) = Matrix3::identity();
        principalInertia = {worldInertia.col[0].x, worldInertia.col[1].y, worldInertia.col[2].z, 0.0f};
        report(DefaultError::Message::Warning, 0x45465,
               "Failed to diagonalize inertia matrix (" + std::to_string(id) + ")", 0x80B);
    }
    principalFrame.rotation.renormalize();
}

// ---------------------------------------------------------------------------
// The hull object

// @func 0x00A2A7E0 hkgpConvexHull::hkgpConvexHull
ConvexHull::ConvexHull() : m_data(new HullImpl) {}

// @func 0x00A2AC58 hkgpConvexHull::~hkgpConvexHull
// @func 0x00A2B3B0 hkgpConvexHull::~hkgpConvexHull (deleting)
ConvexHull::~ConvexHull() { delete m_data; }

int ConvexHull::build(const Vector4* points, int count, const BuildConfig& config)
{
    m_data->config = config;
    return m_data->build(points, count, false, nullptr);
}

// @func 0x00A32060 hkgpConvexHull::build
int ConvexHull::build(const StridedVertices& points, const BuildConfig& config)
{
    std::vector<Vector4> packed(std::max(points.count, 0));
    const char* source = reinterpret_cast<const char*>(points.vertices);
    for (Vector4& p : packed) {
        float xyzIn[3];
        std::memcpy(xyzIn, source, sizeof(xyzIn));
        p = {xyzIn[0], xyzIn[1], xyzIn[2], 0.0f};
        source += points.stride;
    }
    return build(packed.data(), int(packed.size()), config);
}

// @func 0x00A322B8 hkgpConvexHull::buildMassProperties
// NOTE: the console returns failure when the properties already exist (0) or could not be
// computed; here false means the hull has none.
bool ConvexHull::buildMassProperties()
{
    m_data->buildMassProperties();
    return m_data->hasMassProperties;
}

// @func 0x00A33850 hkgpConvexHull::absoluteScale
bool ConvexHull::absoluteScale(float distance)
{
    const BuildConfig config = m_data->config;
    const bool hadIndices = m_data->hasIndices, hadMassProperties = m_data->hasMassProperties;
    std::vector<Vector4> points;
    fetchPositions(points);

    switch (m_data->dimensions) {
    case 0: {
        // A small octahedron around the point.
        const Vector4 p = points[0];
        const float half = distance * 0.5f;
        points = {{p.x + half, p.y, p.z, 0.0f}, {p.x - half, p.y, p.z, 0.0f}, {p.x, p.y + half, p.z, 0.0f},
                  {p.x, p.y - half, p.z, 0.0f}, {p.x, p.y, p.z + half, 0.0f}, {p.x, p.y, p.z - half, 0.0f}};
        break;
    }
    case 1: {
        // A thin box-like bar around the line.
        const Vector4 a = points[0], b = points[1];
        const Vector4 side = calculatePerpendicularNormalizedVector(b - a);
        const Vector4 other = normalized((b - a).cross(side));
        const float half = distance * 0.5f;
        for (const Vector4& end : {a, b})
            for (const Vector4& offset : {side * half, other * half}) {
                points.push_back(end + offset);
                points.push_back(end - offset);
            }
        break;
    }
    case 2: {
        // The outline moved both ways along its normal.
        const Vector4 offset = xyz(m_data->projectionPlane()) * distance;
        const std::vector<Vector4> corners = points;
        Vector4 centre{};
        for (const Vector4& p : corners) {
            centre = centre + xyz(p) * (1.0f / float(corners.size()));
            points.push_back(p + offset);
            points.push_back(p - offset);
        }
        if (build(points.data(), int(points.size()), config) != 3) {
            // Too small for a solid: start again from its middle.
            build(&centre, 1, config);
            return m_data->dimensions == 0 && absoluteScale(distance);
        }
        points.clear();
        break;
    }
    case 3: {
        // Each face moved out along its normal.
        const std::vector<HullMesh::Vertex>& vertices = m_data->vertices();
        for (const HullMesh::Triangle& t : m_data->triangles()) {
            if (!t.alive)
                continue;
            const Vector4 corner[3] = {vertices[t.vertex[0]].position, vertices[t.vertex[1]].position,
                                       vertices[t.vertex[2]].position};
            const Vector4 normal = normalized((corner[1] - corner[0]).cross(corner[2] - corner[0]));
            if (!(std::fabs(normal.lengthSquared3() - 1.0f) < kPlaneTolerance))
                continue;
            for (const Vector4& p : corner)
                points.push_back(xyz(p) + normal * distance);
        }
        break;
    }
    default:
        report(DefaultError::Message::Error, 0x172CDF48, "Invalid dimemsions for that operation", 0x1A0);
        return false;
    }

    if (!points.empty())
        build(points.data(), int(points.size()), config);
    if (m_data->dimensions != 3)
        return false;
    if (hadIndices)
        m_data->buildIndices();
    if (hadMassProperties)
        m_data->buildMassProperties();
    return true;
}

// @func 0x00A26EE0 hkgpConvexHull::getDimensions
int ConvexHull::getDimensions() const { return m_data->dimensions; }

void ConvexHull::checkMassProperties() const
{
    if (!m_data->hasMassProperties)
        report(DefaultError::Message::Error, 0x79F9D887,
               "No mass properties available (" + std::to_string(m_data->id) +
                   ") hkgpConvexHull::buildMassProperties need to be called before this operation.",
               0x16F);
}

// @func 0x00A2A2B0 hkgpConvexHull::getSurfaceArea
float ConvexHull::getSurfaceArea() const
{
    checkMassProperties();
    return m_data->surfaceArea;
}

// @func 0x00A2A3FC hkgpConvexHull::getVolume
float ConvexHull::getVolume() const
{
    checkMassProperties();
    return m_data->volume;
}

// @func 0x00A2A548 hkgpConvexHull::getCenterOfMass
const Vector4& ConvexHull::getCenterOfMass() const
{
    checkMassProperties();
    return m_data->centerOfMass;
}

// @func 0x00A2A694 hkgpConvexHull::getWorldInertia
const Matrix3& ConvexHull::getWorldInertia() const
{
    checkMassProperties();
    return m_data->worldInertia;
}

void ConvexHull::fetchPositions(std::vector<Vector4>& out) const
{
    out.clear();
    if (m_data->dimensions < 3) {
        for (int v : m_data->outline)
            out.push_back(xyz(m_data->vertices()[v].position));
        return;
    }
    for (const HullMesh::Vertex& v : m_data->vertices())
        if (v.alive)
            out.push_back(xyz(v.position));
}

const std::vector<Vector4>& ConvexHull::getPlanes() const
{
    m_data->buildIndices();
    return m_data->planes;
}

void ConvexHull::fetchTriangles(std::vector<int>& out) const
{
    out.clear();
    std::vector<int> order(m_data->vertices().size(), -1);
    int next = 0;
    for (std::size_t i = 0; i < order.size(); ++i)
        if (m_data->vertices()[i].alive)
            order[i] = next++;
    for (const HullMesh::Triangle& t : m_data->triangles())
        if (t.alive)
            for (int v : t.vertex)
                out.push_back(order[v]);
}

} // namespace hk::gpconvexhull

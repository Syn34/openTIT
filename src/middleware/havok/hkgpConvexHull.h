// hkgpConvexHull: the geometry-processing convex hull. Points are snapped to a 14-bit
// integer grid and the hull is grown one point at a time with exact integer predicates,
// so the topology is always consistent. The hull may be 0 to 3 dimensional; plane
// (index) and mass-property data are built on request.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "middleware/havok/hkMath.h"
#include "middleware/havok/hkReferencedObject.h"

namespace hk {

// hkStridedVertices: `count` points of three floats, `stride` bytes apart.
struct StridedVertices {
    const float* vertices = nullptr;
    int count = 0;
    int stride = 0;
};

namespace gpconvexhull {

// hkgpConvexHull::BuildConfig: how a convex hull is built from points (the accurate
// inertia tensor computer builds one per convex shape).
// NOTE: flag names follow the Havok SDK's BuildConfig, checked against how the builder
// uses each of them.
struct BuildConfig {
    BuildConfig();

    bool allowLowerDimensions;             // +0x00 flat, straight and single-point input gives a hull too
    bool largestTrianglePlane;             // +0x01 three points: take their real plane instead of a fixed one
    float minCosAngle;                     // +0x04 faces closer than this share a plane (0.99999)
    bool setSourceIndices;                 // +0x08 keep each input's index in its vertex's w
    bool buildIndices;                     // +0x09 number vertices and build the planes (on)
    bool buildMassProperties;              // +0x0A
    bool sortInputs;                       // +0x0B insert the points in grid order (on)
    bool internalInputs;                   // +0x0C the points are grid coordinates already
    bool checkForDegeneratedMassProperties; // +0x0D
    bool ensureContainment;                // +0x0E push the planes out until they hold every vertex
};

// Triangle mesh with edge adjacency and reference-counted vertices (hkgpAbstractMesh, the
// base of the hull).
class HullMesh : public BaseObject {
public:
    struct Vertex {
        Vector4 position;                  // the input point (w: see setSourceIndices)
        std::int32_t grid[3] = {};         // grid coordinates
        int references = 0;                // triangles using the vertex
        int index = -1;                    // set by buildIndices
        bool alive = false;
    };
    // The triangle on the other side of an edge, and which of its edges that is.
    struct Link {
        int triangle = -1;
        int edge = 0;
    };
    // Edge e runs from vertex[e] to vertex[(e + 1) % 3], counter-clockwise from outside.
    struct Triangle {
        int vertex[3] = {-1, -1, -1};
        Link link[3];
        std::int64_t normal[3] = {};       // grid-space plane: normal . x + offset
        std::int64_t offset = 0;
        int planeIndex = -1;               // set by buildIndices
        int visited = 0;
        bool alive = false;
    };

    ~HullMesh() override;
    // Removes every vertex and triangle.
    virtual void clear();

    const std::vector<Vertex>& vertices() const { return m_vertices; }
    const std::vector<Triangle>& triangles() const { return m_triangles; }
    int numVertices() const { return m_numVertices; }
    int numTriangles() const { return m_numTriangles; }

protected:
    int addVertex(const Vertex& vertex);
    int addTriangle(int a, int b, int c);
    // Removes the triangle, and each of its vertices no other triangle uses.
    void removeTriangle(int triangle);
    void bind(int triangleA, int edgeA, int triangleB, int edgeB);

    std::vector<Vertex> m_vertices;
    std::vector<Triangle> m_triangles;
    std::vector<int> m_freeVertices, m_freeTriangles;
    int m_numVertices = 0;
    int m_numTriangles = 0;
};

// hkgpConvexHullImpl.
class HullImpl : public HullMesh {
public:
    // Grid coordinate g of a point p: g = (p - origin) * scale.
    struct Quantization {
        Vector4 origin;
        Vector4 scale{1.0f, 1.0f, 1.0f, 0.0f};
        Vector4 inverseScale{1.0f, 1.0f, 1.0f, 0.0f};
    };

    HullImpl();

    BuildConfig config;

    // Builds the hull; returns its dimension, or -1. `planar` builds the outline of the
    // points seen along the projection plane's normal; `quantization` shares another
    // hull's grid instead of fitting one.
    int build(const Vector4* points, int count, bool planar, const Quantization* quantization);
    void buildIndices();
    void buildMassProperties();
    void setProjectionPlane(const Vector4& plane) { m_projectionPlane = plane; }
    const Vector4& projectionPlane() const { return m_projectionPlane; }

    Vector4 worldPosition(const Vertex& vertex) const;
    // Which input point the vertex came from (needs setSourceIndices).
    int sourceIndex(int vertex) const;
    // Mean of the (snapped) vertices.
    const Vector4& centroid();

    int gridSize = (1 << 13) - 1;
    int dimensions = -1;
    std::uint32_t id = 0;                  // printed by the error messages
    bool hasIndices = false;
    bool hasMassProperties = false;
    bool degeneratedMassProperties = false;
    std::vector<Vector4> planes;
    std::vector<int> outline;              // 0-2 dimensions: the vertices in order

    float volume = 0.0f;
    float surfaceArea = 0.0f;
    Vector4 centerOfMass;
    Matrix3 worldInertia;                  // unit mass, about the centre of mass
    Transform principalFrame;              // inertia axes at the centre of mass
    Vector4 principalInertia;

private:
    void reset(bool keepProjectionPlane);
    void setQuantization(const Vector4* points, int count);
    void quantize(const Vector4* points, int count, std::vector<Vertex>& out) const;
    int buildLine(std::vector<Vertex>& input);
    int buildOutline(std::vector<Vertex>& input);
    int buildSolid(std::vector<Vertex>& input);
    void insertPoint(const Vertex& point);
    void solidMassProperties();
    void outlineMassProperties();

    Quantization m_quantization;
    Vector4 m_projectionPlane;             // 2 dimensions
    Vector4 m_centroid;
    bool m_hasCentroid = false;
    int m_visit = 0;
};

// hkgpConvexHull: the hull object the rest of the engine handles.
class ConvexHull : public ReferencedObject {
public:
    ConvexHull();
    ~ConvexHull() override;
    ConvexHull(const ConvexHull&) = delete;
    ConvexHull& operator=(const ConvexHull&) = delete;

    // Builds the hull of the points; returns its dimension, or -1.
    int build(const StridedVertices& points, const BuildConfig& config);
    int build(const Vector4* points, int count, const BuildConfig& config);
    // Grid coordinates run to +-size. The console's 13 bits (the default) keep plane normals
    // in 32 bits; the 64-bit ones here allow up to kFineGrid.
    void setGridSize(int size) { m_data->gridSize = size; }
    static constexpr int kDefaultGrid = (1 << 13) - 1;
    static constexpr int kFineGrid = (1 << 18) - 1;
    // Computes the mass properties if they are not there yet; false when there is
    // no hull to compute them for.
    bool buildMassProperties();
    void buildIndices() { m_data->buildIndices(); }
    // Grows the hull by `distance` all round; a point, line or outline becomes solid.
    // False when even that gives no solid hull.
    bool absoluteScale(float distance);

    int getDimensions() const;
    // The mass property getters; each reports an error first when
    // buildMassProperties has not been run (the stale values are still returned).
    float getVolume() const;
    float getSurfaceArea() const;
    const Vector4& getCenterOfMass() const;
    const Matrix3& getWorldInertia() const;

    // The hull's corners, and its faces as inward-facing-negative planes and triangles
    // (indices into the corners). The planes are built if they are not there yet.
    void fetchPositions(std::vector<Vector4>& out) const;
    const std::vector<Vector4>& getPlanes() const;
    void fetchTriangles(std::vector<int>& out) const;

    const HullImpl& data() const { return *m_data; }

private:
    void checkMassProperties() const;

    HullImpl* m_data;                      // +0x08
};

} // namespace gpconvexhull
} // namespace hk

// hkGeomConvexHullBuilder and hkGeometryUtility::createConvexGeometry: the older of
// Havok's two hull builders. It gives a triangulated hull as half-edges over the points it
// kept; the convex vertices shape derives its face connectivity from it.
#pragma once

#include <cstdint>
#include <vector>

#include "middleware/havok/hkMath.h"

namespace hk {

// hkGeomEdge: half-edge starting at `vertex`; `mirror` runs the other way along the same
// edge and `next` follows it round the same triangle (all are indices).
struct GeomEdge {
    std::uint16_t vertex = 0;
    std::uint16_t mirror = 0;
    std::uint16_t next = 0;
    std::uint16_t information = 0;   // scratch mark
};

// hkGeomHull.
struct GeomHull {
    GeomHull();

    const Vector4* vertexBase = nullptr;
    std::vector<GeomEdge> edges;
};

// One triangle of a hull, by the half-edges that bound it.
struct GeomTriangle {
    Vector4 normal;
    int edge[3];
};

namespace GeomConvexHullBuilder {

// hkGeomConvexHullTolerances. NOTE: field names are descriptive, not original.
struct Tolerances {
    bool removeFlatVertices = false;        // +0x00 drop points that do not shape the hull
    bool normalizeInput = false;            // +0x01 work in a unit box
    bool removeCollinearInput = false;      // +0x02
    float weldDistanceSquared = 2e-5f;      // +0x04
    float collinearSquared = 4e-6f;         // +0x08
    float flatVertex = 1e-6f;               // +0x0C
    float containment = 0.05f;              // +0x14 how far a point may stick out
    float opposingNormalSquared = 1e-6f;    // +0x18
};

// In all of these a vertex takes part while its w is 0.

// Hulls of one, two and three points. Three points on a line give their two ends.
void buildSingle(GeomHull& hull, int vertex);
void buildTwo(GeomHull& hull, int a, int b);
void buildTriangle(GeomHull& hull, int a, int b, int c);

// Hull of vertices first..last (hull.vertexBase is set to the array).
void buildHull(const Tolerances& tolerances, std::vector<Vector4>& vertices, int first, int last, GeomHull& hull);

// Marks (w = 1) the vertices of the range that lie on an edge's line between its ends or
// inside a flat area. True when it marked any.
bool markFlatVertices(const Tolerances& tolerances, std::vector<Vector4>& vertices, int first, int last,
                      GeomHull& hull);

// The planes (n . x + w <= 0 inside) and triangles of a hull. A flat hull also gets a
// plane along each edge of its outline, and sets `flat`.
void computePlanes(const Tolerances& tolerances, const GeomHull& hull, const std::vector<Vector4>& vertices,
                   std::vector<Vector4>& planes, std::vector<GeomTriangle>& triangles, bool& flat);

// True when the hull is closed and holds all the points.
bool isValid(const Tolerances& tolerances, const Vector4* points, int count, const GeomHull& hull,
             const std::vector<Vector4>& vertices);

// Moves the points into a unit box around the origin; extents/centre undo it.
void normalizePoints(std::vector<Vector4>& points, Vector4& extents, Vector4& centre);
void restorePoints(std::vector<Vector4>& points, const Vector4& extents, const Vector4& centre);

} // namespace GeomConvexHullBuilder

namespace GeometryUtility {

// NOTE: the enumerators' names are guesses from what the values switch on.
enum class HullMode { Accurate = 0, Default = 1, SimplifyInput = 2 };

// hkGeometryUtility::createConvexGeometry: welds the points, builds their hull and
// returns it over just the points it uses.
void createConvexGeometry(const Vector4* points, int count, GeomHull& hull, std::vector<Vector4>& usedVertices,
                          HullMode mode);

} // namespace GeometryUtility
} // namespace hk

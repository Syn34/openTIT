// hkcdGsk / hkpGskCache: the convex-convex closest-feature solver behind the GSK agents.
//
// Two convex shapes are reduced to their "cores" (the shapes without convex radius). The
// solver finds the closest pair of features of the cores -- a vertex, edge or face of A
// against one of B, named by vertex ids -- and the separating normal and distance between
// them. The feature found last time is kept in a 12-byte hkpGskCache so the next frame
// starts from it.
#pragma once
#include <cstdint>

#include "middleware/havok/hkCollisionAgents.h"
#include "middleware/havok/hkConvexShape.h"
#include "middleware/havok/hkForwarders.h"
#include "middleware/havok/hkMath.h"

namespace hk {

class ContactMgr;
struct ConstraintOwner;

// hkpGskCache: the closest feature of a convex pair. The first dimA vertex ids are on A,
// the next dimB on B (dimA + dimB <= 4). maxDimA/maxDimB cap how many vertices a feature
// of each shape may have (15 = no cap: more than three collision spheres).
struct GskFeatureCache {
    std::uint16_t vertices[4] = {};   // +0x00
    std::uint8_t dimA = 0;            // +0x08
    std::uint8_t dimB = 0;            // +0x09
    std::uint8_t maxDims = 0;         // +0x0A high nibble A, low nibble B
    std::uint8_t flags = 0;           // +0x0B bit 7: set by the agents (see PredGskAgent3)

    int maxDimA() const { return maxDims >> 4; }
    int maxDimB() const { return maxDims & 0xF; }
    void setMaxDims(int a, int b) { maxDims = std::uint8_t((a << 4) | (b & 0xF)); }

    // Starts the cache from one vertex of each shape: the support point of A towards B's
    // first vertex and the support point of B back towards it.
    void init(const ConvexShape& shapeA, const ConvexShape& shapeB, const Transform& aTb);
    // As init, but a non-extruded triangle B is taken whole (dimB = 3).
    void initForTriangle(const ConvexShape& shapeA, const ConvexShape& shapeB, const Transform& aTb);
};

namespace gsk {

// hkcdGsk's working simplex: the current feature as points in each shape's own space
// (w = vertex id). The console keeps each count in its own 16-byte slot.
struct Simplex {
    int dimA = 0;                     // +0x00
    int dimB = 0;                     // +0x10
    int maxDimA = 0;                  // +0x20
    int maxDimB = 0;                  // +0x30
    bool computePenetration = false;  // +0x40 resolve overlaps (else just report them)
    bool featureChanged = false;      // +0x50 the feature differs from the one passed in
    Vector4 verticesA[4];             // +0x60
    Vector4 verticesB[4];             // +0x120

    // Loads the cached feature's vertices from the shapes.
    void load(const GskFeatureCache& cache, const ConvexShape& shapeA, const ConvexShape& shapeB);
};

// getClosestFeature's result flags.
enum Status : int {
    kStatusOk = 0,
    kStatusPenetrating = 4,   // the cores overlap
};

// Finds the closest features of the two cores, starting from `simplex`, and leaves them
// in it. `normalAndDistanceOut` gets the separating normal in A's space (pointing from B
// to A) and, in w, the core distance. When the cores overlap the result is
// kStatusPenetrating; with simplex.computePenetration the normal and (negative) distance
// are those of the smallest separating translation, otherwise they are left as they were.
int getClosestFeature(Simplex& simplex, const ConvexShape& shapeA, const ConvexShape& shapeB,
                      const Transform& aTb, Vector4& normalAndDistanceOut);
// As above; when the cores are apart `closestOnAOut` also gets the point of A's core
// nearest to B's core (A's space).
int getClosestFeature(Simplex& simplex, const ConvexShape& shapeA, const ConvexShape& shapeB,
                      const Transform& aTb, Vector4& normalAndDistanceOut, Vector4& closestOnAOut);

// The smallest translation that separates two overlapping cores (expanding polytope),
// starting from the overlapping feature. Returns false when no answer was found within
// the iteration budget; the best estimate is still written.
bool getPenetration(const ConvexShape& shapeA, const ConvexShape& shapeB, const Transform& aTb,
                    const Simplex& start, float epsilon, Vector4& normalAndDistanceOut, Simplex& featureOut);

// hkcdGsk::GetClosestPointInput: the pair as the GSK agents pass it.
struct ClosestPointInput {
    const Transform* aTb = nullptr;          // +0x00 B's frame in A's
    const Transform* transformA = nullptr;   // +0x10 A in the world
    const ConvexShape* shapeA = nullptr;     // +0x20
    const ConvexShape* shapeB = nullptr;     // +0x30
    float tolerance = 0.0f;                  // +0x40 collision tolerance
};

// The closest point between the two shapes' surfaces, starting from (and updating) the
// cached feature. normalOut gets the world separating normal (B to A) with the surface
// distance in w. When that distance is below the tolerance, pointOut gets the contact
// point on B's surface (world) and the result is true.
// NOTE: the console returns 1 for "no point" and 0 for a point.
bool getClosestPoint(const ClosestPointInput& input, GskFeatureCache& cache, Vector4& normalOut, Vector4& pointOut);

// How far two features are apart: `dimA` vertices of A (1 to 3) against `dimB` of B, all in one space. `direction`
// is roughly the normal, from B to A. The normal and the distance along it come out exactly, together with the
// point of A's feature that is nearest to B's. False for combinations that are no contact feature.
bool featureSeparation(int dimA, int dimB, const Vector4* a, const Vector4* b, const Vector4& direction,
                       Vector4& normalAndDistanceOut, Vector4& pointOnAOut);

// Stores the simplex's feature in the cache: A's ids then B's, each in descending order.
void storeFeature(const Simplex& simplex, GskFeatureCache& cache);

} // namespace gsk

// How a new closest feature relates to the manifold's points (matchManifoldPoint).
enum class ManifoldMatch : int {
    kNone = 0,        // no point uses the feature
    kFound = 1,       // a point has exactly this feature; it is now the first point
    kZombified = 2,   // a point on the same single vertex was made a zombie
};

// Looks for the manifold point that belongs to `feature`. A point with the same feature
// moves to the front. Otherwise, when the feature has a single vertex on one side, a point
// that also sits on just that vertex has moved on: it loses its feature (zombie).
ManifoldMatch matchManifoldPoint(GskManifold& manifold, const GskFeatureCache& feature);

// Re-checks the manifold points from `firstPoint` on against the shapes' current placement.
// `vertices` holds the manifold's vertex list as positions in A's space (A's vertices
// first, then B's moved into A's frame). A point whose feature parts are further apart
// than sqrt(maxDistanceSquared), or whose closest points have left the feature (the pair
// now has a different closest feature), is handed back to the contact manager and
// removed, with the vertices nothing uses any more. Returns true when a point was removed
// for leaving its feature.
bool verifyManifold(GskManifold& manifold, const Vector4* vertices, float maxDistanceSquared, int firstPoint,
                    ContactMgr& mgr, ConstraintOwner& owner);

// What addManifoldPoint did with the new point. 0..3 name the manifold slot whose point
// was replaced (the new point's contact data went to contactPoints[slot]).
enum ManifoldAddResult : int {
    kManifoldPointAdded = 4,         // inserted as the first point
    kManifoldPointRejected = 5,      // not kept (the manifold keeps a better spread)
    kManifoldPointLost = 6,          // an old point was dropped but the manager refused the new one
};

// hkpGskManifold_addPoint: adds the closest point of `feature` as the manifold's first
// point. While there is room the contact manager is asked for an id (or, with
// `allowPotential` and a feature that is not a face of B, the point waits with id 0xFFFF).
// A full manifold keeps the four of the five points that span the largest area (the new
// point only replaces an old one when it is clearly deeper). `contactPoints` holds the
// current points in manifold order, the new one at index 4 when the manifold is full;
// `newPoint` receives the given id.
int addManifoldPoint(GskManifold& manifold, const CdBody& bodyA, const CdBody& bodyB,
                     const ProcessCollisionInput& input, ProcessCollisionOutput& output,
                     const GskFeatureCache& feature, ProcessCdPoint& newPoint, ProcessCdPoint* contactPoints,
                     ContactMgr& mgr, bool allowPotential);

// The current contact points of manifold points [firstPoint, count): closest points of
// each feature (vertices in A's space as for verifyManifold), measured along the shared
// separating normal (A space, B to A) and moved into the world with transformA.
void writeManifoldContactPoints(const GskManifold& manifold, int firstPoint, const Vector4* vertices,
                                const Vector4& normal, float radiusA, float radiusB, const Transform& transformA,
                                ProcessCdPoint* out);

// hkpGskManifold cleanup: hands every committed contact point of the manifold back to the
// contact manager and empties it.
void releaseManifoldPoints(GskManifold& manifold, ContactMgr& mgr, ConstraintOwner& owner);

} // namespace hk

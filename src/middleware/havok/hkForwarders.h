// Small Havok virtuals that forward to a member object or read a member table:
// wrapper shapes (bounding-volume shapes, BV trees), motion setters that hand over to
// the swept motion state, height-field samples, welding tables, simple collectors,
// constraint validity checks, mesh-body accessors and variable-width int arrays.
// NOTE: members are placed and named from their use in the accessors.
#pragma once
#include <cstdint>
#include <cstddef>
#include <mutex>
#include <vector>

#include "middleware/havok/hkHeightFieldShape.h"
#include "middleware/havok/hkCollectors.h"
#include "middleware/havok/hkConvexShape.h"
#include "middleware/havok/hkMath.h"
#include "middleware/havok/hkMoppCode.h"
#include "middleware/havok/hkReferencedObject.h"
#include "middleware/havok/hkShapeContainer.h"

namespace hk {

// ---- wrapper shapes -----------------------------------------------------------------

// hkpBvShape: a child shape guarded by a cheap bounding-volume shape; its box is the
// bounding volume's box.
class BvShape : public Shape {
public:
    void getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const override;
    // Rays go straight to the child (one shape-key level down, key 0).
    bool castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const override;
    void castRayWithCollector(const ShapeRayCastInput& input, const CdBody& cdBody,
                              RayHitCollector& collector) const override;

    const Shape* m_boundingVolumeShape = nullptr;   // +0x10
    const Shape* m_childShape = nullptr;
};

// hkpTransformShape: a child shape placed by a rigid transform.
class TransformShape : public Shape {
public:
    void getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const override;
    int calcSizeForSpu(const CalcSizeForSpuInput& input, int spuBufferSizeLeft) const override;
    float getMaximumProjection(const Vector4& direction) const override;
    // The ray is moved into the child's frame; a hit's normal is rotated back and the
    // key below this shape is 0 (its only child).
    bool castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const override;
    void castRayWithCollector(const ShapeRayCastInput& input, const CdBody& cdBody,
                              RayHitCollector& collector) const override;

    const Shape* m_childShape = nullptr;          // +0x14
    mutable int m_childShapeSizeForSpu = 0;       // +0x18
    Transform m_transform;                        // +0x30
};

// Size on an SPU of a wrapper of `ownSize` bytes and its child: the child travels
// inside the wrapper's transfer when it is stored right behind it (size recorded as 0),
// otherwise its size is recorded for a separate transfer. -1 when it does not fit.
int wrapperSizeForSpu(const void* wrapper, int ownSize, const Shape& child, const CalcSizeForSpuInput& input,
                      int spuBufferSizeLeft, int& childSizeOut);

// Shapes that keep a box around their geometry in their own frame: placing the shape
// moves the box centre and grows the half extents by the absolute rotation.
// hkpExtendedMeshShape and hkpPlaneShape store centre and half extents, the
// compressed mesh its corners.
Aabb transformedLocalBox(const Transform& localToWorld, const Vector4& centre, const Vector4& halfExtents,
                         float tolerance);

class ExtendedMeshShapeBounds {
public:
    void getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const;
    Vector4 m_aabbHalfExtents;   // +0x90
    Vector4 m_aabbCenter;        // +0xA0
};

// hkpPlaneShape: a plane (normal, w = offset) bounded by a box.
class PlaneShape : public HeightFieldShape {
public:
    void getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const override;
    void castRayWithCollector(const ShapeRayCastInput& input, const CdBody& cdBody,
                              RayHitCollector& collector) const override;
    // Hits only rays that cross the plane from its front to its back, inside the
    // plane's bounding box. NOTE: like the console, the hit replaces the output
    // without comparing it with the fraction already there.
    bool castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const override;
    // A sphere swept from input.m_from to input.m_to that ends up touching the plane
    // from the front (deeper than m_maxExtraPenetration), inside the bounding box,
    // is reported to the collector with the plane normal.
    void castSphere(const SphereCastInput& input, const CdBody& cdBody, RayHitCollector& collector) const override;
    // Per sphere: the plane normal and, in w, the distance of the sphere's surface.
    void collideSpheres(const CollideSpheresInput& input, Vector4* outputArray) const override;

    Vector4 m_plane;             // +0x10
    Vector4 m_aabbCenter;        // +0x20
    Vector4 m_aabbHalfExtents;   // +0x30
};

// hkpConvexPieceShape's own geometry: its display vertices, rounded by the radius.
class ConvexPieceShapeVertices {
public:
    void getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const;
    // One sphere of the convex radius per vertex.
    const Vector4* getCollisionSpheres(Vector4* buffer) const;

    float m_radius = 0.0f;                 // +0x10
    const Vector4* m_vertices = nullptr;   // +0x18
    int m_numVertices = 0;                 // +0x1C
};

// hkpCompressedMeshShape welding: per-triangle welding info of each chunk (chunks
// that reference another chunk share its table) and of the big triangles.
class CompressedMeshWelding {
public:
    static constexpr std::uint16_t kNoReference = 0xFFFF;
    static constexpr std::uint8_t kWeldingTypeNone = 6;
    struct Chunk {
        int numTriangles = 0;
        std::vector<std::uint16_t> weldingInfo;
        std::uint16_t reference = kNoReference;   // chunk whose geometry (and welding) is shared
    };
    struct BigTriangle {
        std::uint16_t weldingInfo = 0;
    };
    // Keys hold the chunk (1-based; 0 = big triangle) above m_bitsForSubpart.
    void setWeldingInfo(ShapeKey key, std::uint16_t weldingInfo);
    // Any type but "none" gives every chunk a welding entry per triangle.
    void setWeldingType(std::uint8_t weldingType);

    int m_bitsForSubpart = 0;                 // +0x1C
    std::uint32_t m_triangleIndexMask = 0;    // +0x20 (big triangles)
    std::uint32_t m_chunkTriangleMask = 0;    // +0x24
    std::uint8_t m_weldingType = kWeldingTypeNone;   // +0x2C
    std::vector<BigTriangle> m_bigTriangles;  // +0x6C
    std::vector<Chunk> m_chunks;              // +0x78
};

// hkpMeshShape welding set-up: welding entries are numbered across the subparts, each
// subpart starting where the previous one's triangles end.
class MeshWeldingInit {
public:
    static constexpr std::uint8_t kWeldingTypeNone = 6;
    struct Subpart {
        int numTriangles = 0;     // +0x1C
        int triangleOffset = 0;   // +0x34
    };
    // "None" drops the welding table; any other type numbers the subparts' triangles and
    // sizes the table to one entry per triangle.
    void initWeldingInfo(std::uint8_t weldingType);

    std::vector<Subpart> m_subparts;          // +0x34
    std::vector<std::uint16_t> m_weldingInfo; // +0x40
    std::uint8_t m_weldingType = kWeldingTypeNone;   // +0x4C
};

// hkpStaticCompoundShape on an SPU: only static (fixed or keyframed) bodies go there,
// and every instance's shape must fit the 256-byte child buffer. Each instance keeps
// its shape's size (in 16-byte units, from bit 7) in the flag word stored in the w of
// its transform's translation (a float of the form 0x3Fxxxxxx).
class StaticCompoundSpuSize {
public:
    struct Instance {
        std::uint32_t translationW = 0x3F000000u;   // +0x0C of the instance
        const Shape* shape = nullptr;               // +0x30
    };
    int calcSizeForSpu(const CalcSizeForSpuInput& input, int spuBufferSizeLeft) const;

    mutable std::vector<Instance> m_instances;   // +0x20
};

// The default ray query for shapes with only a closest-hit castRay: cast with the
// collector's early-out fraction and report the hit (normal in world space) for `cdBody`.
void castRayWithCollectorViaCastRay(const Shape& shape, const ShapeRayCastInput& input, const CdBody& cdBody,
                                    RayHitCollector& collector);

// hkpSampledHeightFieldShape's sample access: subclasses provide the storage; the base
// versions only complain.
class SampledHeightFieldDefaults {
public:
    float getHeightAt(int x, int z) const;
    bool getTriangleFlip() const;
    // The base class has no sphere test of its own: it only reports that.
    void collideSpheres(const PlaneShape::CollideSpheresInput& input, Vector4* outputArray) const;
};

// hkHeightFieldRayForwardingCollector: hands the height field's hits (normals in the
// height field's frame) to the real collector in world space and adopts its early-out.
class HeightFieldRayForwardingCollector : public RayHitCollector {
public:
    void addRayHit(const CdBody& cdBody, const ShapeRayCastCollectorOutput& hitInfo) override;

    RayHitCollector* m_collector = nullptr;   // +0x08
};

// hkpSampledHeightFieldShape's coarse min/max tree: per level a grid of (min, max)
// height boxes.
class SampledHeightFieldCoarseTree {
public:
    struct Level {
        const Vector4* minMax = nullptr;   // two vectors per cell
        int pad[2] = {0, 0};
        int xRes = 0;
        int zRes = 0;
    };
    // The box of cell (x, z) of `level`; outside the grid nothing is written.
    void getCoarseMinMax(int level, int x, int z, Vector4& minOut, Vector4& maxOut) const;

    const Level* m_levels = nullptr;   // +0x10
    int m_coarseness = 0;              // +0x1C: the finest stored level
};

class CompressedMeshShapeBounds {
public:
    void getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const;
    Aabb m_bounds;               // +0xA0
};

// The BV-tree shapes that wrap one child shape (hkpMoppBvTreeShape's shape collection,
// hkpTriSampledHeightFieldBvTreeShape's triangle collection): both the box and the
// container come from the child.
class SingleChildBvTreeShape : public BvTreeShape {
public:
    // Without a tree of their own to ask, every child is a candidate.
    void queryAabb(const Aabb& aabb, std::vector<ShapeKey>& hits) const override;
    void getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const override;
    const ShapeContainer* getContainer() const override;

    const Shape* m_child = nullptr;
};
// The child shape collection must fit the 256-byte SPU child buffer; a MOPP code built
// for the PPU only keeps the tree off the SPU.
class MoppBvTreeShape : public SingleChildBvTreeShape {
public:
    int calcSizeForSpu(const CalcSizeForSpuInput& input, int spuBufferSizeLeft) const override;

    // The queries below run the MOPP code (hkMoppCode.h) to find the child shapes.
    void queryAabb(const Aabb& aabb, std::vector<ShapeKey>& hits) const override;
    // Writes at most `maxNumKeys` keys and returns how many children were found.
    int queryAabb(const Aabb& aabb, ShapeKey* hits, int maxNumKeys) const;
    void queryObb(const Transform& obbToMopp, const Vector4& halfExtents, float tolerance,
                  std::vector<ShapeKey>& hits) const;
    bool castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const override;
    void castRayWithCollector(const ShapeRayCastInput& input, const CdBody& cdBody,
                              RayHitCollector& collector) const override;
    int castRayBundle(const ShapeRayBundleCastInput& input, ShapeRayBundleCastOutput& output,
                      int activeMask) const override;

    const MoppCode* m_code = nullptr;
    mutable int m_childSizeForSpu = 0;
};
class TriSampledHeightFieldBvTreeShape : public SingleChildBvTreeShape {
public:
    int calcSizeForSpu(const CalcSizeForSpuInput& input, int spuBufferSizeLeft) const override;
    // Rays go straight to the height field under the triangle collection.
    bool castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const override;
    void castRayWithCollector(const ShapeRayCastInput& input, const CdBody& cdBody,
                              RayHitCollector& collector) const override;

    // Keys of the triangles of every grid cell under the box.
    void queryAabb(const Aabb& aabb, std::vector<ShapeKey>& hits) const override;
    void queryObb(const Transform& obbToTree, const Vector4& halfExtents, float tolerance,
                  std::vector<ShapeKey>& hits) const;

private:
    const Shape& heightField() const;
public:

    mutable int m_childSizeForSpu = 0;
    // Drop everything again when the samples under the box all lie on one side of it.
    bool m_wantAabbRejectionTest = false;   // +0x20
};

// hkpMultiSphereShape: up to eight spheres (w = radius); they are its collision spheres.
class MultiSphereShape {
public:
    static constexpr int kMaxSpheres = 8;
    const Vector4* getCollisionSpheres(Vector4* buffer) const;
    // Box around every sphere placed by `localToWorld`, grown by `tolerance`.
    void getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const;
    // The nearest entry into any sphere, for rays that start outside it and move
    // towards it; replaces the output only when closer (key: invalid, the spheres
    // are not children).
    bool castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const;
    // Every sphere the ray enters is reported, nearest first (extraInfo = its index).
    void castRayWithCollector(const ShapeRayCastInput& input, const CdBody& cdBody,
                              RayHitCollector& collector) const;

    int m_numSpheres = 0;              // +0x10
    Vector4 m_spheres[kMaxSpheres];    // +0x20
};

// ---- height fields --------------------------------------------------------------------

// hkpCompressedSampledHeightFieldShape: 16-bit samples mapped linearly onto heights.
class CompressedSampledHeightFieldShape {
public:
    // Bytes needed on an SPU, or -1 when they do not fit.
    int calcSizeForSpu(int spuBufferSizeLeft) const;
    float getHeightAt(int x, int z) const;

    int m_xRes = 0;                          // samples per row
    const std::uint16_t* m_storage = nullptr;
    float m_offset = 0.0f;
    float m_scale = 0.0f;
};

// hkpStorageSampledHeightFieldShape: float samples stored row by row.
class StorageSampledHeightFieldShape {
public:
    int calcSizeForSpu(int spuBufferSizeLeft) const;
    float getHeightAt(int x, int z) const;

    int m_xRes = 0;
    const float* m_storage = nullptr;
};

// hkpTriSampledHeightFieldCollection is defined in hkMeshShapes.h.

// hkpMeshShape (and its fast / storage variants): welding info per triangle, stored
// for all subparts in one array; a key holds the subpart in its top bits.
class MeshShapeWelding {
public:
    struct Subpart {
        int triangleOffset = 0;   // first entry of this subpart in the welding array
    };
    void setWeldingInfo(ShapeKey key, std::int16_t weldingInfo);

    int m_numBitsForSubpartIndex = 0;
    const Subpart* m_subparts = nullptr;
    std::int16_t* m_weldingInfo = nullptr;
};

// ---- collectors and agents -----------------------------------------------------------

// hkpSimpleClosestContactCollector: keeps the closest contact reported.
class SimpleClosestContactCollector {
public:
    virtual ~SimpleClosestContactCollector() = default;
    virtual void addCdPoint(const CdPoint& point);

    float m_earlyOutDistance = 0.0f;   // +0x04
    bool m_hasHit = false;             // +0x08
    ContactPoint m_hitPoint;           // +0x10
};

// hkpClosestCdPointCollector: keeps the closest point with the root collidables and
// shape keys of both bodies.
class ClosestCdPointCollector {
public:
    virtual ~ClosestCdPointCollector() = default;
    virtual void addCdPoint(const CdPoint& point);

    float m_earlyOutDistance = 0.0f;   // +0x04
    RootCdPoint m_hitPoint{};          // +0x10 (root collidable A null until a hit)
    Vector4 m_unweldedNormal;          // +0x40
};

// hkpClosestRayHitCollector: keeps the closest ray hit with its shape-key path.
class ClosestRayHitCollector {
public:
    virtual ~ClosestRayHitCollector() = default;
    virtual void addRayHit(const CdBody& cdBody, const ShapeRayCastCollectorOutput& hitInfo);

    float m_earlyOutHitFraction = 1.0f;   // +0x04
    WorldRayCastOutput m_rayHit;          // +0x10
};

// hkpCdPointCollector: receives closest points / contacts; hits beyond
// m_earlyOutDistance are of no interest.
class CdPointCollector {
public:
    virtual ~CdPointCollector() = default;
    virtual void addCdPoint(const CdPoint& point) = 0;

    float m_earlyOutDistance = 3.40282e38f;   // +0x04
};

// hkpSymmetricAgentFlipCollector: for agents run with the bodies swapped. A point on B
// with B's normal becomes the matching point on A: moved across the gap and with the
// normal reversed, the bodies exchanged.
class SymmetricAgentFlipCollector : public CdPointCollector {
public:
    explicit SymmetricAgentFlipCollector(CdPointCollector& collector) : m_collector(&collector) {}
    void addCdPoint(const CdPoint& point) override;

    CdPointCollector* m_collector;   // +0x08
};

// hkpSymmetricAgentFlipCastCollector: the same for linear casts, where the point moves
// along the cast path by the hit fraction (kept in the normal's w).
class SymmetricAgentFlipCastCollector : public CdPointCollector {
public:
    SymmetricAgentFlipCastCollector(const Vector4& path, CdPointCollector& collector)
        : m_path(path), m_collector(&collector) {}
    void addCdPoint(const CdPoint& point) override;

    Vector4 m_path;                  // +0x10
    CdPointCollector* m_collector;   // +0x20
};

// hkpFixedBufferCdPointCollector: hits are written by an implementation function
// shared with the SPU code, installed at start-up.
class FixedBufferCdPointCollector : public CdPointCollector {
public:
    using AddCdPointFunc = void (*)(const CdPoint& point, FixedBufferCdPointCollector& collector);
    static AddCdPointFunc s_addCdPointImplementation;

    FixedBufferCdPointCollector() = default;
    FixedBufferCdPointCollector(RootCdPoint* results, int capacity) : m_results(results), m_capacity(capacity) {}
    void addCdPoint(const CdPoint& point) override;
    // The usual implementation: stores points until the buffer is full, then replaces
    // the farthest one whenever a nearer point comes in.
    static void storePoint(const CdPoint& point, FixedBufferCdPointCollector& collector);

    RootCdPoint* m_results = nullptr;   // +0x10
    int m_capacity = 0;                 // +0x20
    int m_numPoints = 0;                // +0x30
};

// hkpFixedBufferRayHitCollector: the same for ray hits.
class FixedBufferRayHitCollector : public RayHitCollector {
public:
    using AddRayHitFunc = void (*)(const CdBody& cdBody, const ShapeRayCastCollectorOutput& hitInfo,
                                   FixedBufferRayHitCollector& collector);
    static AddRayHitFunc s_addRayHitImplementation;   // 0x011E6738

    FixedBufferRayHitCollector() = default;
    FixedBufferRayHitCollector(WorldRayCastOutput* results, int capacity)
        : m_results(results), m_next(results), m_capacity(capacity) {}
    void addRayHit(const CdBody& cdBody, const ShapeRayCastCollectorOutput& hitInfo) override;
    // The usual implementation: stores hits until the buffer is full, then replaces the
    // farthest one whenever a nearer hit comes in.
    static void storeHit(const CdBody& cdBody, const ShapeRayCastCollectorOutput& hitInfo,
                         FixedBufferRayHitCollector& collector);

    WorldRayCastOutput* m_results = nullptr;       // +0x10
    WorldRayCastOutput* m_next = nullptr;          // +0x20
    int m_capacity = 0;                            // +0x30
    int m_numOutputs = 0;                          // +0x40
    const Collidable* m_rootCollidable = nullptr;  // +0x50 reported instead of the body's root
};

// hkpGskBaseAgent's time-of-impact bookkeeping: the separating normal is only valid
// for the time it was computed at.
class GskBaseAgentTim {
public:
    // A warp of the simulation time from oldTime to newTime keeps a normal computed at
    // oldTime (moving it to newTime) and invalidates any other.
    void warpTime(float oldTime, float newTime);

    float m_timeOfSeparatingNormal = -1.0f;   // +0x18
    Vector4 m_separatingNormal;               // +0x20
};

// hkpGskManifold: the contact manifold of a convex pair. It keeps up to four contact
// points and the list of feature vertices they use (the first numVertsA from body A,
// then numVertsB from body B). Each point names its feature (dimA vertices of A plus
// dimB of B, at most four in total) by index into that list, and carries the contact
// point id given to it by the contact manager.
class GskManifold {
public:
    using ContactPointId = std::uint16_t;
    using VertexId = std::uint16_t;
    static constexpr int kMaxPoints = 4;
    static constexpr int kMaxVertices = 16;

    struct CachePoint {
        std::uint8_t dimA = 0;
        std::uint8_t dimB = 0;
        ContactPointId id = 0;
        std::uint8_t vertices[4] = {};   // indices into the vertex list
    };

    // Removes the point at `index` (the last point takes its slot), then drops every
    // vertex no remaining point uses and renumbers the points' vertex references.
    void removePoint(int index);

    std::uint8_t m_numVertsA = 0;
    std::uint8_t m_numVertsB = 0;
    std::uint8_t m_numContactPoints = 0;
    CachePoint m_points[kMaxPoints];
    VertexId m_vertices[kMaxVertices] = {};
};

// hkpGskBaseAgent's contact points as kept in its hkpGskManifold. A potential point
// waits with the id 0xFFFF until the contact manager commits it; a zombie keeps its
// id but no longer has features.
class GskBaseAgentPoints {
public:
    using ContactPointId = GskManifold::ContactPointId;
    static constexpr ContactPointId kPotentialId = 0xFFFF;

    // Gives the pending (potential) point its committed id.
    void commitPotential(ContactPointId newId);
    // Turns the point `id` into a zombie.
    void createZombie(ContactPointId id);
    // Removes the point `id` (if the cache holds it) and its now unused vertices.
    void removePoint(ContactPointId id);

private:
    GskManifold::CachePoint* findPoint(ContactPointId id);

    GskManifold m_cache;   // +0x30
};

// hkpConvexListAgent: while the pair is near enough it runs as an hkpGskBaseAgent on
// the list's hull and owns the contact points in its GSK manifold; otherwise the child
// agents of its list own them and these calls have nothing to do.
class ConvexListAgentPoints : public GskBaseAgentPoints {
public:
    void commitPotential(ContactPointId newId);
    void createZombie(ContactPointId id);
    void removePoint(ContactPointId id);

    bool m_inGskMode = false;   // +0x78
};

// ---- constraints ----------------------------------------------------------------------

// hkpConstraintData::isValid for the constraint kinds that check their set-up.
class ConstraintDataValidity {
public:
    // hkpConstraintData::RuntimeInfo: the size and alignment of the solver results a
    // constraint instance has to provide.
    struct RuntimeInfo {
        int sizeOfExternalRuntime = 0;
        int numSolverResults = 0;
    };
    virtual ~ConstraintDataValidity() = default;
    virtual bool isValid() const = 0;
    virtual void getRuntimeInfo(bool wantRuntime, RuntimeInfo& infoOut) const
    {
        (void)wantRuntime;
        infoOut = RuntimeInfo{};
    }
};

class PulleyConstraintData : public ConstraintDataValidity {
public:
    bool isValid() const override;
    float m_ropeLength = 0.0f;        // +0x70
    float m_leverageOnBodyB = 0.0f;   // +0x74
};

class PointToPathConstraintData : public ConstraintDataValidity {
public:
    bool isValid() const override;
    const void* m_path = nullptr;                  // +0x18
    std::int8_t m_angularConstrainedDOF = 0;       // +0x20 (non-zero once set up)
};

// Constraints whose set-up is two constraint-space bases (one per body); they are
// valid when both bases are orthonormal (hkpPointToPlaneConstraintData,
// hkpRotationalConstraintData, hkpHingeLimitsData).
class TwoBasisConstraintData : public ConstraintDataValidity {
public:
    bool isValid() const override;
    Rotation m_basisA;   // +0x20
    Rotation m_basisB;   // +0x50 (+0x60 when the bases carry a pivot)
};

// The two-basis constraints that also check their limits or gear set-up. Each is
// valid when both constraint-space bases are orthonormal and its own parameters are
// consistent (see the isValid bodies). Members are listed at their console offsets.
class BallAndSocketConstraintData : public ConstraintDataValidity {
public:
    bool isValid() const override;
    // NOTE: two set-up flags of the atoms; either one marks the pivots as set.
    std::int8_t m_pivotsSet = 0;            // +0x42
    std::uint8_t m_stabilizationSet = 0;    // +0x52
};

class HingeConstraintData : public TwoBasisConstraintData {
public:
    bool isValid() const override;
    std::int8_t m_transformsSet = 0;        // +0xA2
    std::uint8_t m_stabilizationSet = 0;    // +0xB6
};

class LimitedHingeConstraintData : public TwoBasisConstraintData {
public:
    bool isValid() const override;
    std::int8_t m_transformsSet = 0;        // +0xA2
    std::uint8_t m_angularLimitsEnabled = 0;// +0xB2 (NOTE: role inferred)
    std::uint8_t m_frictionEnabled = 0;     // +0xD2 (NOTE: role inferred)
    std::uint8_t m_stabilizationSet = 0;    // +0xE6
};

class CogWheelConstraintData : public TwoBasisConstraintData {
public:
    bool isValid() const override;
    float m_cogWheelRadiusA = 0.0f;         // +0xA4
    float m_cogWheelRadiusB = 0.0f;         // +0xA8
};

class RackAndPinionConstraintData : public TwoBasisConstraintData {
public:
    bool isValid() const override;
    float m_pinionRadiusOrScrewPitch = 0.0f;   // +0xA4
};

class PrismaticConstraintData : public TwoBasisConstraintData {
public:
    bool isValid() const override;
    float m_minLinearLimit = 0.0f;          // +0xC8
    float m_maxLinearLimit = 0.0f;          // +0xCC
};

// Cone/twist/plane limits shared by hkpRagdollConstraintData and hkpRagdollLimitsData.
struct RagdollLimits {
    float m_planesMinAngle = 0.0f;
    float m_planesMaxAngle = 0.0f;
    float m_coneMinAngle = 0.0f;   // must be the "unused" marker -100
    float m_coneMaxAngle = 0.0f;
    float m_twistMinAngle = 0.0f;
    float m_twistMaxAngle = 0.0f;
};

class RagdollConstraintData : public TwoBasisConstraintData {
public:
    bool isValid() const override;
    std::int8_t m_transformsSet = 0;        // +0xA2
    std::uint8_t m_stabilizationSet = 0;    // +0x14A
    RagdollLimits m_limits;
};

class RagdollLimitsData : public TwoBasisConstraintData {
public:
    bool isValid() const override;
    RagdollLimits m_limits;
};

class WheelConstraintData : public TwoBasisConstraintData {
public:
    bool isValid() const override;
    float m_suspensionMin = 0.0f;           // +0xA4
    float m_suspensionMax = 0.0f;           // +0xA8
    Rotation m_steeringBasis;               // +0xD0 (axle / steering axes)
    Rotation m_suspensionBasis;             // +0x100
};

// hkpBreakableConstraintData / hkpMalleableConstraintData wrap another constraint.
class WrappingConstraintData : public ConstraintDataValidity {
public:
    bool isValid() const override;
    // The wrapped constraint decides what runtime data is needed.
    void getRuntimeInfo(bool wantRuntime, RuntimeInfo& infoOut) const override;
    const ConstraintDataValidity* m_constraintData = nullptr;
};

// ---- animation ------------------------------------------------------------------------

// hkaAnimatedReferenceFrame: the motion extracted from a clip's root.
class AnimatedReferenceFrame {
public:
    virtual ~AnimatedReferenceFrame() = default;
    // The reference frame at `time`.
    virtual void getReferenceFrame(float time, QsTransform& motionOut) const = 0;
    // The change of the frame from `time` to `nextTime`, `loops` wraps of the clip apart.
    virtual void getDeltaReferenceFrame(float time, float nextTime, int loops, QsTransform& deltaMotionOut,
                                        float cropStartAmount, float cropEndAmount) const = 0;
};

// hkaAnimation's extracted-motion queries forward to its reference frame.
class AnimationExtractedMotion {
public:
    void getExtractedMotionReferenceFrame(float time, QsTransform& motionOut) const;
    void getExtractedMotionDeltaReferenceFrame(float time, float nextTime, int loops, QsTransform& deltaMotionOut,
                                               float cropStartAmount, float cropEndAmount) const;

    const AnimatedReferenceFrame* m_extractedMotion = nullptr;   // +0x18
};

// ---- scene / mesh data ----------------------------------------------------------------

// hkMemoryMeshBody: the body's world transform.
class MemoryMeshBody {
public:
    // @func 0x00A07E0C hkMemoryMeshBody::getTransform
    void getTransform(Matrix4& transformOut) const { transformOut = m_transform; }
    // @func 0x00A07F68 hkMemoryMeshBody::setTransform
    void setTransform(const Matrix4& transform) { m_transform = transform; }

    Matrix4 m_transform;   // +0x10
};

// hkMemoryMeshMaterial: the four lighting colours.
class MemoryMeshMaterial {
public:
    void getColors(Vector4& diffuse, Vector4& ambient, Vector4& specular, Vector4& emissive) const;
    void setColors(const Vector4& diffuse, const Vector4& ambient, const Vector4& specular,
                   const Vector4& emissive);
    // Memory materials take any vertex format and buffer as they are: the format is
    // copied (returns 0, HK_SUCCESS) and the buffer shared (one more reference).
    int createCompatibleVertexFormat(const struct VertexFormat& format, struct VertexFormat& formatOut) const;
    ReferencedObject* createCompatibleVertexBuffer(ReferencedObject* buffer) const;

    Vector4 m_diffuseColor;    // +0x20
    Vector4 m_ambientColor;    // +0x30
    Vector4 m_specularColor;   // +0x40
    Vector4 m_emissiveColor;   // +0x50
};

// hkStorageSkinnedMeshShape: bone sections (a range of the bone set per mesh section).
class StorageSkinnedMeshShape {
public:
    struct BoneSection {
        std::uint32_t meshBuffer;          // +0x00
        std::uint32_t startBoneSetId;      // +0x04
        std::uint32_t numBoneSets;         // +0x08
        std::uint32_t meshSection;         // +0x0C
        std::uint16_t firstBone;           // +0x10
        std::uint16_t numBones;            // +0x12
        std::uint8_t pad14[0x0C];
        Vector4 bounds;                    // +0x20
    };
    // @func 0x00A0D124 hkStorageSkinnedMeshShape::getBoneSection
    void getBoneSection(int index, BoneSection& sectionOut) const { sectionOut = m_boneSections[std::size_t(index)]; }
    void addBoneSection(const BoneSection& section);

    // A mesh section: the shared buffer it draws from (counted reference) and its
    // range in it.
    // NOTE: the two 16-bit members are named from their use as a range.
    struct MeshSection {
        ReferencedObject* meshBuffer = nullptr;
        std::uint16_t first = 0;
        std::uint16_t count = 0;
    };
    // Copies section `index` into `sectionOut`, moving its buffer reference over.
    void getMeshSection(int index, MeshSection& sectionOut) const;
    // Appends a section drawing `count` entries from `first` of `meshBuffer` (the shape
    // takes a reference on it).
    void addMeshSection(ReferencedObject* meshBuffer, std::uint16_t first, std::uint16_t count);
    // Orders the bone sections by their first bone (stable).
    void sortBoneSections();

    std::vector<MeshSection> m_meshSections;   // +0x08
    std::vector<BoneSection> m_boneSections;   // +0x14
};

// hkp3AxisSweep: the extents of the swept world.
class AxisSweep3 {
public:
    void getExtents(Vector4& worldMin, Vector4& worldMax) const;

    Vector4 m_aabbMin;   // +0x70
    Vector4 m_aabbMax;   // +0x80
};

// Objects that only own a lock: hkReferencedObjectLock (the global reference count
// lock) and hkRegisterCheckUtil.
class ReferencedObjectLock : public ReferencedObject {
public:
    ~ReferencedObjectLock() override;
    // Deleting destructor: destroys and returns the object's bytes to the heap.
    static void destroyAndFree(ReferencedObjectLock* lock);
    std::recursive_mutex m_lock;
};

struct OptionalComponent;

class RegisterCheckUtil : public ReferencedObject {
public:
    // The singleton's create function: a new instance with its own lock.
    static RegisterCheckUtil* create();
    ~RegisterCheckUtil() override;
    static void destroyAndFree(RegisterCheckUtil* util);

    // The process-wide instance (created on first use). It keeps the list of the
    // optional components the application linked in.
    static RegisterCheckUtil& getInstance();
    // Links `component` into the list unless it already is (thread safe).
    void registerComponent(OptionalComponent& component);
    OptionalComponent* firstComponent() const { return m_head; }

    std::mutex m_lock;
    OptionalComponent* m_head = nullptr;   // +0x38
};

// hkAgentNnMachine_FindAgent: the agent two linked collidables share, looked up in the
// collision entries of the one taking part in fewer pairs; null when they have none.
struct LinkedCollidable {
    struct CollisionEntry {
        void* agentEntry = nullptr;
        const LinkedCollidable* partner = nullptr;
    };
    std::uint32_t m_broadPhaseId = 0;                 // +0x14 broad-phase handle id
    std::vector<CollisionEntry> m_collisionEntries;   // +0x50

    // hkpLinkedCollidable::sortEntries' ordering: by the partner's broad-phase id, which
    // makes the entry order independent of the order pairs were found in.
    static bool entryLess(const CollisionEntry& a, const CollisionEntry& b);

    // The console has a checked and an unchecked ("non-deterministic order") copy.
    // @func 0x0086704C hkpLinkedCollidable::getCollisionEntries
    // @func 0x00867058 hkpLinkedCollidable::getCollisionEntriesNonDeterministic
    std::vector<CollisionEntry>& getCollisionEntries() { return m_collisionEntries; }

    // Puts the entries in entryLess order.
    void sortEntries();
    // A copy of the entries in an order that does not depend on timing. Only the entries of
    // a fixed body, which several threads may add to at once, need sorting for that.
    void getCollisionEntriesSorted(bool ownerIsFixed, std::vector<CollisionEntry>& entriesOut) const;
};
void* findAgent(const LinkedCollidable& a, const LinkedCollidable& b);

} // namespace hk

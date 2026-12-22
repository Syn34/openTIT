// hkpShapeContainer: the interface through which collection-like shapes (lists, meshes,
// convex pieces) expose their children, keyed by shape keys. Only the queries the
// ported functions need are modelled; each concrete shape implements its own.
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

#include "middleware/havok/hkAabb.h"

namespace hk {

using ShapeKey = std::uint32_t;
constexpr ShapeKey kInvalidShapeKey = 0xFFFFFFFFu;

class Shape;
struct Transform;
struct Aabb;
struct ShapeRayCastInput;
struct ShapeRayCastOutput;
struct ShapeRayBundleCastInput;
struct ShapeRayBundleCastOutput;
class AabbCastCollector;
struct CdBody;
class RayHitCollector;
struct Vector4;
// hkpShape::CalcSizeForSpuInput: what the SPU collision code will be asked to do.
struct CalcSizeForSpuInput {
    bool midphaseAgent3Registered = false;
    bool isFixedOrKeyframed = false;
    bool hasDynamicMotionSaved = false;
};
struct Collidable;
// hkpCollidable::setShapeSizeForSpu: asks the collidable's shape for the bytes it needs on an
// SPU (stored rounded up to 16). A shape that says no, needs more than 256 bytes or is of a
// kind only the PPU handles gets the collidable marked kForcePpuShapeRequest. `owner`
// describes the body that has it (all false for phantoms).
void updateShapeSizeForSpu(Collidable& collidable, const CalcSizeForSpuInput& owner = {});
// Scratch storage a container may build a temporary child shape in (hkpShapeBuffer).
struct ShapeBuffer {
    alignas(16) std::uint8_t data[512];
};

class ShapeContainer {
public:
    virtual ~ShapeContainer() = default;
    // Counts the keys by walking them; containers that know their size override this.
    virtual int getNumChildShapes() const;
    virtual ShapeKey getFirstKey() const = 0;
    virtual ShapeKey getNextKey(ShapeKey key) const = 0;
    virtual std::uint32_t getCollisionFilterInfo(ShapeKey key) const = 0;
    virtual const Shape* getChildShape(ShapeKey key, ShapeBuffer& buffer) const = 0;
    virtual bool isWeldingEnabled() const { return true; }
};

// hkpShape, as far as the containers need it: shapes that hold children hand out their
// hkpShapeContainer interface.
class Shape {
public:
    virtual ~Shape() = default;
    virtual const ShapeContainer* getContainer() const { return nullptr; }
    // Bounding box of the shape placed by `localToWorld`, grown by `tolerance`.
    virtual void getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const
    {
        (void)localToWorld;
        (void)tolerance;
        (void)out;
    }
    // Bytes the shape (with any child it carries along) needs on an SPU, or -1 when it
    // does not fit in `spuBufferSizeLeft` / cannot go there.
    virtual int calcSizeForSpu(const CalcSizeForSpuInput& input, int spuBufferSizeLeft) const
    {
        (void)input;
        (void)spuBufferSizeLeft;
        return -1;
    }
    // max over the shape of dot(point, direction); by default from its bounding box.
    virtual float getMaximumProjection(const Vector4& direction) const;
    // Ray against the shape in its own frame; only a hit closer than
    // output.hitFraction is reported (normal and fraction replaced).
    virtual bool castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const
    {
        (void)input;
        (void)output;
        return false;
    }
    // Same, reporting hits to `collector`; `cdBody` places the shape in the world.
    virtual void castRayWithCollector(const ShapeRayCastInput& input, const CdBody& cdBody,
                                      RayHitCollector& collector) const
    {
        (void)input;
        (void)cdBody;
        (void)collector;
    }
    // Four rays at once, those in `activeMask` (bit i = ray i); returns the mask of the
    // rays that hit. Shapes without a bundle test of their own cast ray by ray.
    virtual int castRayBundle(const ShapeRayBundleCastInput& input, ShapeRayBundleCastOutput& output,
                              int activeMask) const;

    std::uint8_t m_type = 0;   // hkcdShapeType (+0x8)
};

// hkpBvTreeShape: a shape whose children are found through a bounding-volume tree.
class BvTreeShape : public Shape {
public:
    // Keys of the children whose bounding volumes overlap `aabb` (in the tree's frame).
    virtual void queryAabb(const Aabb& aabb, std::vector<ShapeKey>& hits) const = 0;
    // Reports every child whose bounding volume `from` touches while its centre moves to
    // `to`. By default the children under the box around the whole movement.
    virtual void castAabb(const Aabb& from, const Vector4& to, AabbCastCollector& collector) const;
};

// hkpShapeCollection: a shape that is itself the container of its children.
class ShapeCollection : public Shape, public ShapeContainer {
public:
    // hkpShapeCollection::CollectionType
    enum class CollectionType : std::uint8_t { List = 0, ExtendedMesh = 1, TriSampledHeightField = 2, User = 3, SimpleMesh = 4, MeshShape = 5, ConvexPieceMesh = 6, CompressedMesh = 7, Bv = 8, Max = 9 };
    ShapeCollection() = default;
    // Welding on; the shape type and collection kind as given.
    ShapeCollection(std::uint8_t type, CollectionType collectionType);
    const ShapeContainer* getContainer() const override { return this; }
    bool isWeldingEnabled() const override;
    // The generic collection queries walk every child key (getChildShape into a
    // scratch buffer) and combine the children's answers.
    float getMaximumProjection(const Vector4& direction) const override;
    void getAabb(const Transform& localToWorld, float tolerance, Aabb& out) const override;
    bool castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const override;
    void castRayWithCollector(const ShapeRayCastInput& input, const CdBody& cdBody,
                              RayHitCollector& collector) const override;

protected:
    bool m_disableWelding = false;   // +0x14
    CollectionType m_collectionType = CollectionType::User;   // +0x15
};

// hkpExtendedMeshShape: triangle subparts (strided user meshes) and shape subparts
// (arrays of convex child shapes). Keys of shape-subpart children have the top bit set;
// below it, the subpart index sits in the top m_numBitsForSubpartIndex bits and the
// child index in the rest. The child count is walked once and remembered.
class ExtendedMeshShape : public ShapeCollection {
public:
    enum MaterialIndexStridingType : std::uint8_t { MaterialIndices8 = 1, MaterialIndices16 = 2 };

    // The header both subpart kinds share (hkpExtendedMeshShape::Subpart).
    struct Subpart {
        MaterialIndexStridingType materialIndexStridingType = MaterialIndices8;
        std::int16_t materialStriding = 0;
        std::uint16_t materialIndexStriding = 0;
        const std::uint8_t* materialIndexBase = nullptr;
        const std::uint8_t* materialBase = nullptr;   // each material starts with its filter info
        std::uint16_t numMaterials = 0;
    };
    enum IndexStridingType : std::uint8_t { Indices8 = 1, Indices16 = 2, Indices32 = 3 };
    struct TrianglesSubpart : Subpart {
        int numTriangleShapes = 0;
        const std::uint8_t* vertexBase = nullptr;   // float x, y, z per vertex
        int numVertices = 0;
        std::uint16_t vertexStriding = 0;
        const std::uint8_t* indexBase = nullptr;
        std::uint16_t indexStriding = 0;
        IndexStridingType stridingType = Indices16;
        // Triangles whose index has this bit set have their winding flipped (strips).
        std::uint8_t flipAlternateTriangles = 0;
        int triangleOffset = 0;                      // index of the first welding entry
        // Placement of the vertices: scaled, rotated, then translated.
        float translation[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        float rotation[4] = {0.0f, 0.0f, 0.0f, 1.0f};   // quaternion (x, y, z, w)
        float scaling[4] = {1.0f, 1.0f, 1.0f, 0.0f};
        float extrusion[4] = {0.0f, 0.0f, 0.0f, 0.0f};  // triangles extruded along this
    };
    enum ChildTransformType : std::uint8_t { TransformNone = 0, TransformTranslate = 1, TransformFull = 2 };
    struct ShapesSubpart : Subpart {
        int numChildShapes = 0;
        const Shape* const* childShapes = nullptr;      // convex shapes
        float rotation[4] = {0.0f, 0.0f, 0.0f, 1.0f};   // quaternion
        float translation[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        ChildTransformType transformType = TransformNone;
    };

    static constexpr ShapeKey kShapesSubpartBit = 0x80000000u;

    int getNumChildShapes() const override;
    ShapeKey getFirstKey() const override;
    ShapeKey getNextKey(ShapeKey key) const override;
    std::uint32_t getCollisionFilterInfo(ShapeKey key) const override;
    // A triangle child is built in `buffer` (placed by its subpart's transform);
    // a shape child is returned as it is, or wrapped in a translate / transform
    // shape built in `buffer`.
    const Shape* getChildShape(ShapeKey key, ShapeBuffer& buffer) const override;
    // Bytes needed on an SPU: a fixed 0xF0, provided every shape-subpart child fits
    // in the buffer left after its transform wrapper; -1 otherwise.
    int calcSizeForSpu(const CalcSizeForSpuInput& input, int spuBufferSizeLeft) const override;

    // --- Building a mesh at runtime (the shape then owns its subpart arrays) ----------
    // Appends a default triangles subpart / shapes subpart and returns it for filling.
    TrianglesSubpart& addTrianglesSubpart();
    ShapesSubpart& addShapesSubpart();
    // The same for a subpart that is filled in already: the mesh's box and its number of children grow
    // with it. What it points to stays the caller's. Returns its index.
    int addTrianglesSubpart(const TrianglesSubpart& part);
    int addShapesSubpart(const ShapesSubpart& part);
    // How many triangles of a subpart are too thin to collide with.
    int numDegenerateTriangles(int trianglesSubpart) const;
    // The box around all subparts (hkpExtendedMeshShape::m_aabbCenter / m_aabbHalfExtents); empty (min above
    // max) while there are none.
    const Aabb& cachedAabb() const { return m_cachedAabb; }
    // Selects the welding model. Any model but "none" gets one welding entry per
    // triangle (numbered through each triangles subpart's triangleOffset); "none"
    // drops them.
    void setWeldingType(std::uint8_t weldingType);
    // Stores the welding code of one triangle (keys of shape children are ignored).
    void setWeldingInfo(ShapeKey key, std::uint16_t weldingInfo);
    int getNumChildShapesInSubpart(const ShapesSubpart& part) const;
    // Bounds of a triangles subpart's placed vertices (extrusion and radius not included).
    static void calcTrianglesSubpartAabb(const TrianglesSubpart& part, Aabb& out);
    // Bounds of a shapes subpart's children, placed by the subpart's transform.
    static void calcShapesSubpartAabb(const ShapesSubpart& part, Aabb& out);

    int m_numBitsForSubpartIndex = 12;                     // +0xB4
    const TrianglesSubpart* m_trianglesSubparts = nullptr; // +0xB8 (a lone one is embedded at +0x20)
    int m_numTrianglesSubparts = 0;                        // +0xBC
    const ShapesSubpart* m_shapesSubparts = nullptr;       // +0xC4
    int m_numShapesSubparts = 0;                           // +0xC8
    const std::uint16_t* m_weldingInfo = nullptr;          // +0xD0
    int m_numWeldingInfo = 0;                              // +0xD4
    std::uint8_t m_weldingType = 6;                        // +0xDC (none)
    std::uint32_t m_defaultCollisionFilterInfo = 0;        // +0xE0
    float m_triangleRadius = 0.0f;                         // +0xE8

private:
    // Whether the child for `key` is usable (triangles must not be degenerate).
    bool isValidChild(ShapeKey key) const;

    void growCachedAabb(const Aabb& by);

    mutable std::int32_t m_cachedNumChildShapes = -1;   // +0xE4, negative until counted
    Aabb m_cachedAabb;                                  // +0x90 / +0xA0

    // Owned copies of the subpart / welding arrays once the shape is edited; the
    // pointers above then point into these.
    void ownTrianglesSubparts();
    void assignTriangleOffsets();
    std::vector<TrianglesSubpart> m_ownedTrianglesSubparts;
    std::vector<ShapesSubpart> m_ownedShapesSubparts;
    std::vector<std::uint16_t> m_ownedWeldingInfo;
};

// hkpConvexPieceShape: a convex piece standing for a set of triangles of a display
// mesh; its children are those triangles.
class ConvexPieceShape : public Shape, public ShapeContainer {
public:
    const ShapeContainer* getContainer() const override { return this; }
    // Child keys number the display triangles.
    ShapeKey getFirstKey() const override { return m_numDisplayShapeKeys > 0 ? 0 : kInvalidShapeKey; }
    ShapeKey getNextKey(ShapeKey key) const override
    {
        return int(key) + 1 < m_numDisplayShapeKeys ? key + 1 : kInvalidShapeKey;
    }
    std::uint32_t getCollisionFilterInfo(ShapeKey key) const override
    {
        return m_displayMesh->getContainer()->getCollisionFilterInfo(m_displayShapeKeys[key]);
    }
    const Shape* getChildShape(ShapeKey key, ShapeBuffer& buffer) const override;

    // The piece's vertices are its display triangles' corners: vertex id 3 * triangle
    // index + corner. The supporting vertex is the furthest corner along `direction`.
    void getSupportingVertex(const Vector4& direction, Vector4& supportingVertexOut) const;
    void convertVertexIdsToVertices(const std::uint16_t* ids, int numIds, Vector4* verticesOut) const;

    // Rays are tested against the display triangles; the display mesh's own keys are
    // what the ray's collection filter gets to see.
    bool castRay(const ShapeRayCastInput& input, ShapeRayCastOutput& output) const override;
    void castRayWithCollector(const ShapeRayCastInput& input, const CdBody& cdBody,
                              RayHitCollector& collector) const override;

    ConvexPieceShape() = default;
    // hkpConvexPieceShape::hkpConvexPieceShape(radius): an empty piece (type 0x17).
    // @func 0x008A40D0 hkpConvexPieceShape::hkpConvexPieceShape
    explicit ConvexPieceShape(float radius) : m_radius(radius) { m_type = 0x17; }

private:
    bool acceptsRay(const ShapeRayCastInput& input, int triangle) const;

public:

    float m_radius = 0.0f;                         // +0x10
    const Vector4* m_vertices = nullptr;           // +0x18
    int m_numVertices = 0;                         // +0x1C
    const Shape* m_displayMesh = nullptr;          // +0x20
    const ShapeKey* m_displayShapeKeys = nullptr;  // +0x24
    int m_numDisplayShapeKeys = 0;                 // +0x28
};

// hkpConvexPieceMeshShape: convex pieces built over a display mesh. Child keys number
// the pieces first, then the triangles that belong to no piece.
class ConvexPieceMeshShape : public ShapeCollection {
public:
    struct StreamData {
        const std::uint32_t* m_convexPieceStream;           // +0x08: per piece: header, then display keys
        const std::uint32_t* m_convexPieceOffsets;          // +0x14: start of each piece in the stream
        std::uint32_t m_numConvexPieceOffsets;              // +0x18
        const std::uint32_t* m_convexPieceSingleTriangles;  // +0x20: display keys of lone triangles
    };

    // A piece reports the filter info of its first display triangle.
    std::uint32_t getCollisionFilterInfo(ShapeKey key) const override;
    // Builds the piece (or lone triangle) as an hkpConvexPieceShape in `buffer`; its
    // vertices are stored in the buffer right behind it.
    const Shape* getChildShape(ShapeKey key, ShapeBuffer& buffer) const override;

    float m_radius = 0.0f;                             // +0x20
private:
    const StreamData* m_convexPieceStream = nullptr;   // +0x18
    const Shape* m_displayMesh = nullptr;              // +0x1C
};

// How many shape keys it takes to name a leaf of `shape`: 0 for a shape without children, one
// more than its deepest child otherwise. Contact points keep room for that many when the
// body's construction info leaves the number open.
// NOTE: the original name is not recovered.
int shapeKeyDepth(const Shape& shape);

} // namespace hk
